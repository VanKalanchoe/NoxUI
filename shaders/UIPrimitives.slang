// ============================================================================
// NoxUI Self-Contained Cross-API SDF UI Shader (Vulkan BDA + D3D12 + Metal 4)
// ============================================================================

#ifdef NOX_METAL
struct NoxMetalResourceHeap
{
    Texture2D<float4> textures[4096];
    RWTexture2D<float4> rwTextures[4096];
    RWTexture2D<int> rwTexturesInt[4096];
    RaytracingAccelerationStructure tlases[64];
};
struct NoxMetalSamplerHeap
{
    SamplerState samplers[256];
};
ParameterBlock<NoxMetalResourceHeap> g_NoxResourceHeap;
ParameterBlock<NoxMetalSamplerHeap> g_NoxSamplerHeap;
#endif

enum UIPrimitiveType : uint
{
    UI_PRIM_ROUNDED_RECT  = 0u,
    UI_PRIM_TEXTURED_QUAD = 1u,
    UI_PRIM_MSDF_GLYPH    = 2u,
    UI_PRIM_CUBIC_BEZIER  = 3u,
    UI_PRIM_GLYPH_BITMAP  = 4u, // a glyph from UIGlyphCache: 8-bit coverage, drawn texel for pixel
    UI_PRIM_VIGNETTE      = 5u, // radial edge darkening effect
    UI_PRIM_NOISE         = 6u  // screen-space procedural film grain
};

struct UIClipRect
{
    float4 rect;        // (minX, minY, maxX, maxY) in pixels
    float4 cornerRadii; // (topLeft, topRight, bottomRight, bottomLeft)
};

struct UIPrimitive
{
    float4 bounds;          // (minX, minY, maxX, maxY) in pixels
    float4 color0;          // primary fill / tint
    float4 color1;          // secondary gradient color / MSDF outline color
    float4 borderColor;     // border RGBA
    float4 shadowColor;     // drop shadow / text glow RGBA
    float4 cornerRadii;     // (topLeft, topRight, bottomRight, bottomLeft)
    float4 uvOrP0P1;        // Textured/MSDF: (uMin, vMin, uMax, vMax); Bezier: (p0.xy, p1.xy)
    float4 extraOrP2P3;     // Bezier: (p2,p3); Rect: (gradAngleRad, rotRad, skewX, skewY); Quad: (blurRad, rotRad, skewX, skewY); Vignette: (strength, size, 0, 0); Noise: (amount, mono, seed, 0)
    float2 shadowOffset;    // drop shadow offset in pixels
    float shadowBlur;       // drop shadow / text glow blur radius in pixels (0 = disabled)
    float borderThickness;
    uint type;              // UIPrimitiveType
    uint clipIndex;         // index into UIClipRect buffer
    uint textureIndex;      // bindless slot relative to imageHeapIndexOffset
    uint flags;             // bit0: linearGrad, bit1: radialGrad, bits2-3: blendMode(0=Norm,1=Add,2=Screen,3=Mul), bit4: textGlow, bit5: blurEffect
};

struct UIPushConstants
{
    uint64_t primitiveAddress;
    uint64_t clipRectAddress;
    uint primitiveSlot;
    uint clipRectSlot;
    uint imageHeapIndexOffset;
    uint samplerSlot;
    float2 screenSize;
    uint firstPrimitive;
    uint linearColorOutput;
};

UIPrimitive loadPrimitive(UIPushConstants pc, uint index)
{
#if defined(NOX_VULKAN) || defined(NOX_METAL)
    UIPrimitive* prims = (UIPrimitive*)pc.primitiveAddress;
    return prims[index];
#else
    ByteAddressBuffer buf = ByteAddressBuffer.Handle(uint2(pc.primitiveSlot, 0));
    uint base = index * 160u;
    UIPrimitive p;
    p.bounds      = asfloat(buf.Load4(base + 0u));
    p.color0      = asfloat(buf.Load4(base + 16u));
    p.color1      = asfloat(buf.Load4(base + 32u));
    p.borderColor = asfloat(buf.Load4(base + 48u));
    p.shadowColor = asfloat(buf.Load4(base + 64u));
    p.cornerRadii = asfloat(buf.Load4(base + 80u));
    p.uvOrP0P1    = asfloat(buf.Load4(base + 96u));
    p.extraOrP2P3 = asfloat(buf.Load4(base + 112u));
    float4 w8     = asfloat(buf.Load4(base + 128u));
    p.shadowOffset    = w8.xy;
    p.shadowBlur      = w8.z;
    p.borderThickness = w8.w;
    uint4 w9      = buf.Load4(base + 144u);
    p.type         = w9.x;
    p.clipIndex    = w9.y;
    p.textureIndex = w9.z;
    p.flags        = w9.w;
    return p;
#endif
}

UIClipRect loadClipRect(UIPushConstants pc, uint index)
{
#if defined(NOX_VULKAN) || defined(NOX_METAL)
    UIClipRect* clips = (UIClipRect*)pc.clipRectAddress;
    return clips[index];
#else
    ByteAddressBuffer buf = ByteAddressBuffer.Handle(uint2(pc.clipRectSlot, 0));
    uint base = index * 32u;
    UIClipRect c;
    c.rect        = asfloat(buf.Load4(base + 0u));
    c.cornerRadii = asfloat(buf.Load4(base + 16u));
    return c;
#endif
}

Texture2D loadUITexture(uint slot)
{
#ifdef NOX_METAL
    return g_NoxResourceHeap.textures[slot];
#else
    return Texture2D.Handle(uint2(NonUniformResourceIndex(slot), 0));
#endif
}

SamplerState loadUISampler(uint slot)
{
#ifdef NOX_METAL
    return g_NoxSamplerHeap.samplers[slot];
#else
    return SamplerState.Handle(uint2(slot, 0));
#endif
}

struct UIVSOutput
{
    float4 pos : SV_Position;
    float2 pixelPos : TEXCOORD0;
    float2 uv : TEXCOORD1;
    nointerpolation uint primIndex : TEXCOORD2;
    float2 localPos : TEXCOORD3;
};

[shader("vertex")]
UIVSOutput vertMain(uint vertexId : SV_VertexID, uniform UIPushConstants pc)
{
    const uint primIndex = pc.firstPrimitive + (vertexId / 6u);
    const uint cornerIdx = vertexId % 6u;
    const UIPrimitive prim = loadPrimitive(pc, primIndex);

    // Expand quad bounds to cover soft drop shadows, MSDF text glow, or Bezier stroke thickness.
    float2 padMin = float2(0.0, 0.0);
    float2 padMax = float2(0.0, 0.0);
    if (prim.type == uint(UIPrimitiveType.UI_PRIM_ROUNDED_RECT) && prim.shadowBlur > 0.0)
    {
        const float expand = prim.shadowBlur * 1.5;
        padMin = max(float2(0.0, 0.0), float2(expand, expand) - prim.shadowOffset);
        padMax = max(float2(0.0, 0.0), float2(expand, expand) + prim.shadowOffset);
    }
    else if (prim.type == uint(UIPrimitiveType.UI_PRIM_MSDF_GLYPH) && (prim.flags & 16u) != 0u && prim.shadowBlur > 0.0)
    {
        const float expand = prim.shadowBlur * 1.5 + 2.0;
        padMin = float2(expand, expand);
        padMax = float2(expand, expand);
    }
    else if (prim.type == uint(UIPrimitiveType.UI_PRIM_CUBIC_BEZIER))
    {
        const float strokePad = prim.borderThickness * 0.5 + 2.0;
        padMin = float2(strokePad, strokePad);
        padMax = float2(strokePad, strokePad);
    }

    const float2 pMin = prim.bounds.xy - padMin;
    const float2 pMax = prim.bounds.zw + padMax;
    const float2 center = 0.5 * (prim.bounds.xy + prim.bounds.zw);
    const float2 invScreen = 1.0 / max(pc.screenSize, float2(1.0, 1.0));

    const float2 corners[4] = {
        float2(pMin.x, pMin.y),
        float2(pMax.x, pMin.y),
        float2(pMax.x, pMax.y),
        float2(pMin.x, pMax.y)
    };
    const float2 uvs[4] = {
        float2(prim.uvOrP0P1.x, prim.uvOrP0P1.y),
        float2(prim.uvOrP0P1.z, prim.uvOrP0P1.y),
        float2(prim.uvOrP0P1.z, prim.uvOrP0P1.w),
        float2(prim.uvOrP0P1.x, prim.uvOrP0P1.w)
    };

    static const uint kQuadIndices[6] = { 0u, 3u, 2u, 0u, 2u, 1u };
    const uint c = kQuadIndices[cornerIdx];
    const float2 unrotatedPx = corners[c];
    const float2 localP = unrotatedPx - center;
    float2 px = unrotatedPx;

    // Optional per-primitive 2D skew + rotation around primitive center (stored in extraOrP2P3.yzw)
    const bool supportsLocalXform = (prim.type != uint(UIPrimitiveType.UI_PRIM_CUBIC_BEZIER)) &&
                                    (prim.type != uint(UIPrimitiveType.UI_PRIM_VIGNETTE)) &&
                                    (prim.type != uint(UIPrimitiveType.UI_PRIM_NOISE));
    if (supportsLocalXform)
    {
        const float rot = prim.extraOrP2P3.y;
        const float skX = prim.extraOrP2P3.z;
        const float skY = prim.extraOrP2P3.w;
        if (abs(rot) > 1e-4 || abs(skX) > 1e-4 || abs(skY) > 1e-4)
        {
            const float2 sk = float2(localP.x + localP.y * skX, localP.y + localP.x * skY);
            const float ca = cos(rot);
            const float sa = sin(rot);
            px = center + float2(sk.x * ca - sk.y * sa, sk.x * sa + sk.y * ca);
        }
    }

    // Extrapolate UV cleanly when MSDF glyph quad is expanded for outer glow
    float2 uv = uvs[c];
    if (prim.type == uint(UIPrimitiveType.UI_PRIM_MSDF_GLYPH) && (prim.flags & 16u) != 0u && prim.shadowBlur > 0.0)
    {
        const float2 boxSize = max(prim.bounds.zw - prim.bounds.xy, float2(1e-4, 1e-4));
        const float2 norm = (unrotatedPx - prim.bounds.xy) / boxSize;
        uv = lerp(prim.uvOrP0P1.xy, prim.uvOrP0P1.zw, norm);
    }

    const float2 ndc = float2(px.x * invScreen.x * 2.0 - 1.0,
                              1.0 - px.y * invScreen.y * 2.0);

    UIVSOutput outv;
    outv.pos = float4(ndc, 0.0, 1.0);
    outv.pixelPos = px;
    outv.uv = uv;
    outv.primIndex = primIndex;
    outv.localPos = localP;
    return outv;
}

float median3(float r, float g, float b)
{
    return max(min(r, g), min(max(r, g), b));
}

float sdRoundedBox(float2 p, float2 halfSize, float4 radii)
{
    float2 r = (p.x > 0.0) ? float2(radii.y, radii.z) : float2(radii.x, radii.w);
    float radius = (p.y > 0.0) ? r.y : r.x;
    radius = max(0.0, min(radius, min(halfSize.x, halfSize.y)));
    float2 q = abs(p) - halfSize + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

float sdSegment(float2 p, float2 a, float2 b)
{
    float2 pa = p - a;
    float2 ba = b - a;
    float h = saturate(dot(pa, ba) / max(dot(ba, ba), 1e-6));
    return length(pa - ba * h);
}

float sdCubicBezierApprox(float2 p, float2 p0, float2 p1, float2 p2, float2 p3)
{
    const int STEPS = 20;
    float minDist = 1e9;
    float2 prev = p0;
    for (int i = 1; i <= STEPS; ++i)
    {
        float t = float(i) / float(STEPS);
        float u = 1.0 - t;
        float2 pt = (u * u * u) * p0
                  + (3.0 * u * u * t) * p1
                  + (3.0 * u * t * t) * p2
                  + (t * t * t) * p3;
        minDist = min(minDist, sdSegment(p, prev, pt));
        prev = pt;
    }
    return minDist;
}

float screenPxRange(Texture2D atlas, float2 uv)
{
    uint w, h;
    atlas.GetDimensions(w, h);
    const float pxRange = 4.0;
    float2 unitRange = float2(pxRange) / float2(max(w, 1u), max(h, 1u));
    float2 screenTexSize = float2(1.0) / max(fwidth(uv), float2(1e-6));
    return max(0.5 * dot(unitRange, screenTexSize), 1.0);
}

float3 srgbToLinear(float3 c)
{
    c = max(c, 0.0);
    float3 low = c / 12.92;
    float3 high = pow((c + 0.055) / 1.055, 2.4);
    return lerp(high, low, step(c, 0.04045));
}

float4 blendOver(float4 fg, float4 bg)
{
    float outA = fg.a + bg.a * (1.0 - fg.a);
    float3 outRGB = (fg.rgb * fg.a + bg.rgb * bg.a * (1.0 - fg.a)) / max(outA, 1e-6);
    return float4(outRGB, outA);
}

float sampleMSDFMaskInBounds(Texture2D atlas, SamplerState samp, float2 uv, float2 uvLo, float2 uvHi)
{
    if (uv.x < uvLo.x || uv.x > uvHi.x || uv.y < uvLo.y || uv.y > uvHi.y)
        return 0.0;
    const float3 msd = atlas.SampleLevel(samp, uv, 0.0).rgb;
    const float sd = median3(msd.r, msd.g, msd.b);
    return smoothstep(0.08, 0.54, sd);
}

[shader("fragment")]
float4 fragMain(UIVSOutput input, uniform UIPushConstants pc) : SV_TARGET0
{
    const UIPrimitive prim = loadPrimitive(pc, input.primIndex);
    const UIClipRect clip = loadClipRect(pc, prim.clipIndex);

    // Clip rect evaluation (supports optional rounded clip corners)
    const float2 clipCenter = 0.5 * (clip.rect.xy + clip.rect.zw);
    const float2 clipHalf = 0.5 * (clip.rect.zw - clip.rect.xy);
    const float clipDist = sdRoundedBox(input.pixelPos - clipCenter, clipHalf, clip.cornerRadii);
    const float clipAlpha = 1.0 - smoothstep(-0.5, 0.5, clipDist);
    if (clipAlpha <= 0.001)
        discard;

    float4 outColor = float4(0.0);

    if (prim.type == uint(UIPrimitiveType.UI_PRIM_ROUNDED_RECT))
    {
        const float2 halfSize = 0.5 * (prim.bounds.zw - prim.bounds.xy);
        const float2 localP = input.localPos;
        const float d = sdRoundedBox(localP, halfSize, prim.cornerRadii);
        const float aa = max(fwidth(d), 0.75);

        // Soft drop shadow behind the box
        if (prim.shadowBlur > 0.0 && prim.shadowColor.a > 0.0)
        {
            const float sdShadow = sdRoundedBox(localP - prim.shadowOffset, halfSize, prim.cornerRadii);
            const float shadowA = 1.0 - smoothstep(-prim.shadowBlur * 0.35, prim.shadowBlur, sdShadow);
            outColor = float4(prim.shadowColor.rgb, prim.shadowColor.a * shadowA);
        }

        // Fill (solid, angled linear gradient, or radial gradient)
        float4 fillColor = prim.color0;
        if ((prim.flags & 2u) != 0u)
        {
            const float2 uvBox = (localP + halfSize) / max(halfSize * 2.0, float2(1.0));
            const float t = saturate(length((uvBox - 0.5) * 2.0));
            fillColor = lerp(prim.color0, prim.color1, t);
        }
        else if ((prim.flags & 1u) != 0u)
        {
            const float2 uvBox = (localP + halfSize) / max(halfSize * 2.0, float2(1.0));
            const float ang = prim.extraOrP2P3.x;
            const float2 dir = float2(sin(ang), cos(ang));
            const float t = saturate(dot(uvBox - 0.5, dir) + 0.5);
            fillColor = lerp(prim.color0, prim.color1, t);
        }

        const float fillAlpha = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);
        if (fillAlpha > 0.0)
            outColor = blendOver(float4(fillColor.rgb, fillColor.a * fillAlpha), outColor);

        // Crisp inner/centered border
        if (prim.borderThickness > 0.0 && prim.borderColor.a > 0.0)
        {
            const float halfBorder = prim.borderThickness * 0.5;
            const float borderDist = abs(d + halfBorder) - halfBorder;
            const float borderAlpha = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, borderDist);
            if (borderAlpha > 0.0)
                outColor = blendOver(float4(prim.borderColor.rgb, prim.borderColor.a * borderAlpha), outColor);
        }
    }
    else if (prim.type == uint(UIPrimitiveType.UI_PRIM_TEXTURED_QUAD))
    {
        Texture2D tex = loadUITexture(pc.imageHeapIndexOffset + prim.textureIndex);
        SamplerState samp = loadUISampler(pc.samplerSlot);
        float4 sampled;
        if ((prim.flags & 32u) != 0u && prim.extraOrP2P3.x > 0.01)
        {
            // 17-tap Vogel-disk Gaussian blur (clamped to primitive UV rect so sprites/crops never bleed)
            const float2 uvLo = min(prim.uvOrP0P1.xy, prim.uvOrP0P1.zw);
            const float2 uvHi = max(prim.uvOrP0P1.xy, prim.uvOrP0P1.zw);
            const float2 uvSpan = max(uvHi - uvLo, float2(1e-5, 1e-5));
            const float2 boxSize = max(prim.bounds.zw - prim.bounds.xy, float2(1.0, 1.0));
            const float2 radiusUV = (prim.extraOrP2P3.x * 0.65) * (uvSpan / boxSize);

            float4 accum = tex.Sample(samp, clamp(input.uv, uvLo, uvHi));
            float wSum = 1.0;
            const float goldenAngle = 2.39996323;
            for (int i = 0; i < 16; ++i)
            {
                const float r = sqrt((float(i) + 0.5) / 16.0);
                const float theta = float(i) * goldenAngle;
                const float2 offset = float2(cos(theta), sin(theta)) * r * radiusUV;
                const float w = exp(-r * r * 2.2);
                accum += tex.SampleLevel(samp, clamp(input.uv + offset, uvLo, uvHi), 0.0) * w;
                wSum += w;
            }
            sampled = (accum / wSum) * prim.color0;
        }
        else if ((prim.flags & 64u) != 0u)
        {
            // Nearest (pixel art): at a texel's centre the linear sampler returns that texel alone.
            float2 texSize;
            tex.GetDimensions(texSize.x, texSize.y);
            sampled = tex.SampleLevel(samp, (floor(input.uv * texSize) + 0.5) / texSize, 0.0) * prim.color0;
        }
        else
        {
            sampled = tex.Sample(samp, input.uv) * prim.color0;
        }

        const float2 halfSize = 0.5 * (prim.bounds.zw - prim.bounds.xy);
        const float d = sdRoundedBox(input.localPos, halfSize, prim.cornerRadii);
        const float aa = max(fwidth(d), 0.75);
        const float mask = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);
        outColor = float4(sampled.rgb, sampled.a * mask);
    }
    else if (prim.type == uint(UIPrimitiveType.UI_PRIM_MSDF_GLYPH))
    {
        Texture2D atlas = loadUITexture(pc.imageHeapIndexOffset + prim.textureIndex);
        SamplerState samp = loadUISampler(pc.samplerSlot);
        const float2 uvLo = min(prim.uvOrP0P1.xy, prim.uvOrP0P1.zw);
        const float2 uvHi = max(prim.uvOrP0P1.xy, prim.uvOrP0P1.zw);

        // Optional silky soft outer glow around MSDF glyph (24-tap Gaussian disk, zero neighbor-glyph bleed)
        if ((prim.flags & 16u) != 0u && prim.shadowBlur > 0.0 && prim.shadowColor.a > 0.0)
        {
            const float2 uvSpan = max(uvHi - uvLo, float2(1e-5, 1e-5));
            const float2 boxSize = max(prim.bounds.zw - prim.bounds.xy, float2(1.0, 1.0));
            const float2 radiusUV = (min(prim.shadowBlur, 24.0) * 0.62) * (uvSpan / boxSize);
            float glowAccum = sampleMSDFMaskInBounds(atlas, samp, input.uv, uvLo, uvHi);
            float wSum = 1.0;
            const float goldenAngle = 2.39996323;
            for (int i = 0; i < 24; ++i)
            {
                const float r = sqrt((float(i) + 0.5) / 24.0);
                const float theta = float(i) * goldenAngle;
                const float2 off = float2(cos(theta), sin(theta)) * r * radiusUV;
                const float w = exp(-r * r * 2.6);
                glowAccum += sampleMSDFMaskInBounds(atlas, samp, input.uv + off, uvLo, uvHi) * w;
                wSum += w;
            }
            const float spreadFade = 1.0 / (1.0 + prim.shadowBlur * 0.085);
            const float glowA = saturate((glowAccum / wSum) * spreadFade) * prim.shadowColor.a;
            outColor = float4(prim.shadowColor.rgb, glowA);
        }

        const bool inGlyph = (input.uv.x >= uvLo.x && input.uv.x <= uvHi.x &&
                              input.uv.y >= uvLo.y && input.uv.y <= uvHi.y);
        if (inGlyph)
        {
            const float3 msd = atlas.Sample(samp, input.uv).rgb;
            const float sd = median3(msd.r, msd.g, msd.b);
            const float pxRange = screenPxRange(atlas, input.uv);
            const float screenPxDist = pxRange * (sd - 0.5);
            float opacity = clamp(screenPxDist + 0.5, 0.0, 1.0);
            if (pc.linearColorOutput != 0u)
            {
                const float lum = dot(prim.color0.rgb, float3(0.299, 0.587, 0.114));
                opacity = pow(opacity, lerp(0.85, 1.18, lum));
            }
            const float4 glyphCol = float4(prim.color0.rgb, prim.color0.a * opacity);
            outColor = (outColor.a > 0.0) ? blendOver(glyphCol, outColor) : glyphCol;
        }
    }
    else if (prim.type == uint(UIPrimitiveType.UI_PRIM_GLYPH_BITMAP))
    {
        Texture2D atlas = loadUITexture(pc.imageHeapIndexOffset + prim.textureIndex);
        SamplerState samp = loadUISampler(pc.samplerSlot);
        float coverage = atlas.Sample(samp, input.uv).r;
        if (pc.linearColorOutput != 0u)
        {
            const float lum = dot(prim.color0.rgb, float3(0.299, 0.587, 0.114));
            coverage = pow(coverage, lerp(0.82, 1.25, lum));
        }
        outColor = float4(prim.color0.rgb, prim.color0.a * coverage);
    }
    else if (prim.type == uint(UIPrimitiveType.UI_PRIM_CUBIC_BEZIER))
    {
        const float d = sdCubicBezierApprox(input.pixelPos,
                                            prim.uvOrP0P1.xy, prim.uvOrP0P1.zw,
                                            prim.extraOrP2P3.xy, prim.extraOrP2P3.zw);
        const float halfW = prim.borderThickness * 0.5;
        const float aa = max(fwidth(d), 0.75);
        const float alpha = 1.0 - smoothstep(halfW - aa * 0.5, halfW + aa * 0.5, d);
        outColor = float4(prim.color0.rgb, prim.color0.a * alpha);
    }
    else if (prim.type == uint(UIPrimitiveType.UI_PRIM_VIGNETTE))
    {
        const float2 halfSize = 0.5 * (prim.bounds.zw - prim.bounds.xy);
        const float d = sdRoundedBox(input.localPos, halfSize, prim.cornerRadii);
        const float aa = max(fwidth(d), 0.75);
        const float mask = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);

        const float2 uvBox = saturate((input.localPos + halfSize) / max(halfSize * 2.0, float2(1.0)));
        const float2 edgeUV = uvBox * (1.0 - uvBox);
        const float strength = max(prim.extraOrP2P3.x, 0.0);
        const float sz = clamp(prim.extraOrP2P3.y, 0.01, 2.0);
        const float vig = (strength > 0.001) ? (1.0 - pow(saturate(edgeUV.x * edgeUV.y * strength), sz)) : 0.0;
        outColor = float4(prim.color0.rgb, prim.color0.a * vig * mask);
    }
    else if (prim.type == uint(UIPrimitiveType.UI_PRIM_NOISE))
    {
        const float2 halfSize = 0.5 * (prim.bounds.zw - prim.bounds.xy);
        const float d = sdRoundedBox(input.localPos, halfSize, prim.cornerRadii);
        const float aa = max(fwidth(d), 0.75);
        const float mask = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);

        const uint2 p = uint2(max(floor(input.pixelPos), float2(0.0, 0.0)));
        const uint s = uint(abs(prim.extraOrP2P3.z) * 100.0);
        uint n1 = p.x * 374761393u + p.y * 668265263u + s * 2246822519u + 1442695041u;
        n1 = (n1 ^ (n1 >> 13u)) * 1274126177u;
        n1 ^= (n1 >> 16u);
        uint n2 = n1 * 747796405u + 2891336453u;
        n2 = ((n2 >> ((n2 >> 28u) + 4u)) ^ n2) * 277803737u;
        n2 ^= (n2 >> 22u);
        uint n3 = n2 * 747796405u + 2891336453u;
        n3 = ((n3 >> ((n3 >> 28u) + 4u)) ^ n3) * 277803737u;
        n3 ^= (n3 >> 22u);
        const float h1 = float(n1 & 0x00FFFFFFu) * (1.0 / 16777215.0);
        const float h2 = float(n2 & 0x00FFFFFFu) * (1.0 / 16777215.0);
        const float h3 = float(n3 & 0x00FFFFFFu) * (1.0 / 16777215.0);
        const float3 grain = (prim.extraOrP2P3.y > 0.5) ? float3(h1, h1, h1) : float3(h1, h2, h3);
        const float amount = saturate(prim.extraOrP2P3.x);
        const float3 rgb = saturate(prim.color0.rgb + (grain - 0.5) * amount * 1.5);
        outColor = float4(rgb, prim.color0.a * mask);
    }

    outColor.a *= clipAlpha;
    if (outColor.a <= 0.001)
        discard;

    if (pc.linearColorOutput != 0u && prim.type != uint(UIPrimitiveType.UI_PRIM_TEXTURED_QUAD))
        outColor.rgb = srgbToLinear(outColor.rgb);

    const uint blendMode = (prim.flags >> 2u) & 3u;
    if (blendMode == 2u)
    {
        // Screen blend (hardware ONE + ONE_MINUS_SRC_COLOR): premultiply by alpha
        outColor.rgb *= outColor.a;
        outColor.a = 1.0;
    }
    else if (blendMode == 3u)
    {
        // Multiply blend (hardware ZERO + SRC_COLOR): lerp toward white by alpha
        outColor.rgb = lerp(float3(1.0, 1.0, 1.0), outColor.rgb, outColor.a);
        outColor.a = 1.0;
    }

    return outColor;
}
