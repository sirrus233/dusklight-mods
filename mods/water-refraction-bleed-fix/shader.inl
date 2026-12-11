constexpr char shader[] = R"wgsl(
@group(0) @binding(0) var src: texture_2d<f32>;

@group(0) @binding(2) var water: texture_2d<f32>;
@group(0) @binding(3) var levels: texture_2d<f32>;
@group(0) @binding(4) var linearClamp: sampler;
@group(0) @binding(5) var dst: texture_storage_2d<rgba16float,write>;
@group(0) @binding(6) var original: texture_2d<f32>;

@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
    let uv = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
    return vec4f(uv * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn black() -> @location(0) vec4f { return vec4f(0.0); }
@fragment fn restore(@builtin(position) p: vec4f) -> @location(0) vec4f {
    return textureLoad(src, vec2i(p.xy), 0);
}
fn inside(q: vec2i) -> f32 {
    let last = vec2i(textureDimensions(water)) - 1;
    return textureLoad(water, clamp(q,vec2i(0),last), 0).r;
}
// Exclude mixed silhouette pixels from the color donors and the validity test.
// Derive both from the same footprint, including diagonals and thin geometry.
fn safe(q: vec2i) -> f32 {
    var v = inside(q);
    if (v < 0.999) { return 0.0; }
    let radius = clamp(i32(round(f32(textureDimensions(water).y)/1080.0)),1,3);
    for (var d=1; d<=radius; d++) {
        v = min(v, min(inside(q+vec2i(d,0)), inside(q-vec2i(d,0))));
        v = min(v, min(inside(q+vec2i(0,d)), inside(q-vec2i(0,d))));
        v = min(v, min(inside(q+vec2i(d,d)), inside(q-vec2i(d,d))));
        v = min(v, min(inside(q+vec2i(d,-d)), inside(q-vec2i(d,-d))));
    }
    return step(0.999,v);
}
@fragment fn validity(@builtin(position) p: vec4f) -> @location(0) vec4f {
    return vec4f(safe(vec2i(p.xy)));
}

// Store premultiplied RGB and the fraction of valid water. The seed pass
// reads a full-resolution binary validity image. Later passes average pairs
// of rows and columns. Never average an actor color into a background texel.
fn seedAt(id: vec2u) -> vec4f {
    let last = vec2i(textureDimensions(src)) - 1;
    var sum = vec4f(0.0);
    for (var y=0; y<2; y++) {
        for (var x=0; x<2; x++) {
            let q = min(vec2i(id)*2 + vec2i(x,y),last);
            let c = textureLoad(src,q,0);
            let valid = textureLoad(water,q,0).r;
            sum += vec4f(c.rgb,1.0)*valid;
        }
    }
    return sum*0.25;
}
@compute @workgroup_size(8,8) fn reduce(@builtin(global_invocation_id) id: vec3u) {
    if (any(id.xy >= textureDimensions(dst))) { return; }
    let q = vec2i(id.xy)*2;
    let sum = textureLoad(src,q,0) + textureLoad(src,q+vec2i(0,1),0)
            + textureLoad(src,q+vec2i(1,0),0) + textureLoad(src,q+vec2i(1,1),0);
    textureStore(dst,id.xy,sum*0.25);
}
@compute @workgroup_size(8,8) fn seedLevel(@builtin(global_invocation_id) id: vec3u) {
    if (any(id.xy >= textureDimensions(dst))) { return; }
    textureStore(dst,id.xy,seedAt(id.xy));
}

@fragment fn extend(@builtin(position) p: vec4f) -> @location(0) vec4f {
    let q = vec2i(p.xy);
    let c = textureLoad(src,q,0);
    if (textureLoad(water,q,0).r > 0.99) { return c; }
    // Sample progressively larger neighborhoods. Interpolate across scales
    // near the edge of each footprint so the fill moves smoothly with Link.
    let dims = vec2f(textureDimensions(levels,0))*2.0;
    let uv = p.xy/dims;
    var rgb = vec3f(0.0);
    var total = 0.0;
    for (var i=0u; i<textureNumLevels(levels); i++) {
        let a = textureSampleLevel(levels,linearClamp,uv,f32(i));
        let w = (1.0-total)*smoothstep(0.001,0.24,a.a);
        rgb += w*a.rgb/max(a.a,0.00001);
        total += w;
        if (total>0.998) { break; }
    }
    if (total<0.00001) { return c; }
    return vec4f(rgb/total,c.a);
}
// Blend in screen space around the stationary geometry boundary. Never use
// the animated displacement itself to decide the outline of the repair.
// Each mip stores the fraction of usable water in a square neighborhood.
// Nine overlapping footprints cover thin objects and diagonal silhouettes.
fn weight(q: vec2i) -> f32 {
    if (inside(q)<0.01) { return 0.0; }
    let height = f32(textureDimensions(water).y);
    let level = clamp(round(log2(max(height*0.025,2.0)))-1.0,0.0,7.0);
    let uv = (vec2f(q)+0.5)/(2.0*vec2f(textureDimensions(levels,0)));
    let stride = 1.0/vec2f(textureDimensions(levels,u32(level)));
    var least = 1.0;
    for (var y=-1; y<=1; y++) {
        for (var x=-1; x<=1; x++) {
            let tap = uv + vec2f(f32(x),f32(y))*stride;
            least = min(least,textureSampleLevel(levels,linearClamp,tap,level).a);
        }
    }
    return smoothstep(0.0005,0.025,1.0-least);
}
@fragment fn correct(@builtin(position) p: vec4f) -> @location(0) vec4f {
    let q = vec2i(p.xy);
    let a = weight(q);
    if (a<=0.0) { discard; }
    return vec4f(textureLoad(src,q,0).rgb,a);
}
@fragment fn changes(@builtin(position) p: vec4f) -> @location(0) vec4f {
    let q = vec2i(p.xy);
    let a = weight(q);
    if (a<=0.0) { discard; }
    let old = textureLoad(original,q,0).rgb;
    let corrected = mix(old,textureLoad(src,q,0).rgb,a);
    let delta = abs(corrected-old);
    let amount = smoothstep(0.003,0.08,max(delta.r,max(delta.g,delta.b)));
    return vec4f(mix(corrected,vec3f(0.1,1.0,0.25),0.6*amount),1.0);
}
@fragment fn tint(@builtin(position) p: vec4f) -> @location(0) vec4f {
    return vec4f(0.0,0.8,1.0,0.20*inside(vec2i(p.xy)));
}
)wgsl";
