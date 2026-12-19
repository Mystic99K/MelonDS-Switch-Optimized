#version 460

layout (location = 0) in vec3 inUV;
layout (location = 1) in vec4 inColor;
layout (location = 2) flat in uint inFlags;

layout (location = 0) out vec4 outColor;

layout (binding = 0) uniform usampler2DArray CurrentTexture;

layout (std140, binding = 0) uniform MetaUniform
{
    uint NumPolygons;
    uint NumVariants;

    int AlphaRef;

    uint DispCnt;

    // r = Toon
    // g = Fog Density
    // b = Edge Color
    uvec4 ToonTable[34];

    uint ClearColor, ClearDepth, ClearAttr;

    uint FogOffset, FogShift, FogColor;

    int XScroll;

    // only used/updated for rasterisation
    uint CurVariant;
    vec2 InvTextureSize;
};

uint BlendFog(uint color, uint depth)
{
    uint densityid = 0, densityfrac = 0;

    if (depth >= FogOffset)
    {
        depth -= FogOffset;
        depth = (depth >> 2) << FogShift;

        densityid = depth >> 17;
        if (densityid >= 32)
        {
            densityid = 32;
            densityfrac = 0;
        }
        else
        {
            densityfrac = depth & 0x1FFFFU;
        }
    }

    uint density =
        ((ToonTable[densityid].g * (0x20000U - densityfrac)) +
         (ToonTable[densityid + 1].g * densityfrac)) >> 17;
    density = min(density, 128U);

    uint colorRB = color & 0x3F003FU;
    uint colorGA = (color >> 8) & 0x3F003FU;

    uint fogRB = FogColor & 0x3F003FU;
    uint fogGA = (FogColor >> 8) & 0x1F003FU;

    uint finalColorRB = ((fogRB * density) + (colorRB * (128U - density))) >> 7;
    uint finalColorGA = ((fogGA * density) + (colorGA * (128U - density))) >> 7;

    finalColorRB &= 0x3F003FU;
    finalColorGA &= 0x1F003FU;

    return (DispCnt & (1U << 6)) != 0U
        ? bitfieldInsert(color, finalColorGA >> 16, 24, 8)
        : (finalColorRB | (finalColorGA << 8));
}

void main()
{
    int vr = clamp(int(round(inColor.r)), 0, 63);
    int vg = clamp(int(round(inColor.g)), 0, 63);
    int vb = clamp(int(round(inColor.b)), 0, 63);
    int polyalpha = clamp(int(round(inColor.a)), 0, 31);

    uint blendMode = inFlags & 3U;
    bool useTex = (inFlags & 16U) != 0U;
    bool fogEn = (inFlags & 32U) != 0U;
    bool highlight = (inFlags & 64U) != 0U;

    if (blendMode == 2U)
    {
        if (!highlight)
        {
            uint tooncolor = ToonTable[vr >> 1].r;
            vr = int(bitfieldExtract(tooncolor, 0, 8));
            vg = int(bitfieldExtract(tooncolor, 8, 8));
            vb = int(bitfieldExtract(tooncolor, 16, 8));
        }
        else
        {
            vg = vr;
            vb = vr;
        }
    }

    int r = vr;
    int g = vg;
    int b = vb;
    int a = polyalpha;

    if (useTex)
    {
        uvec4 texcolor = texture(CurrentTexture, inUV);
        if (blendMode == 1U || blendMode == 3U)
        {
            // Decal
            if (texcolor.a == 31U)
            {
                r = int(texcolor.r);
                g = int(texcolor.g);
                b = int(texcolor.b);
            }
            else if (texcolor.a > 0U)
            {
                r = int((texcolor.r * texcolor.a) + (uint(vr) * (31U - texcolor.a))) >> 5;
                g = int((texcolor.g * texcolor.a) + (uint(vg) * (31U - texcolor.a))) >> 5;
                b = int((texcolor.b * texcolor.a) + (uint(vb) * (31U - texcolor.a))) >> 5;
            }
            a = polyalpha;
        }
        else
        {
            // Modulate / Toon / Highlight
            r = int((texcolor.r + 1U) * (uint(vr) + 1U) - 1U) >> 6;
            g = int((texcolor.g + 1U) * (uint(vg) + 1U) - 1U) >> 6;
            b = int((texcolor.b + 1U) * (uint(vb) + 1U) - 1U) >> 6;
            a = int((texcolor.a + 1U) * (uint(polyalpha) + 1U) - 1U) >> 5;
        }
    }

    if (blendMode == 2U && highlight)
    {
        uint tooncolor = ToonTable[vr >> 1].r;
        r = min(r + int(bitfieldExtract(tooncolor, 0, 8)), 63);
        g = min(g + int(bitfieldExtract(tooncolor, 8, 8)), 63);
        b = min(b + int(bitfieldExtract(tooncolor, 16, 8)), 63);
    }

    if (polyalpha == 0)
        a = 31;

    if (a <= AlphaRef)
        discard;

    if (fogEn && (DispCnt & (1U << 7)) != 0U)
    {
        uint depth24 = uint(clamp(gl_FragCoord.z, 0.0, 1.0) * 16777215.0);
        uint packedColor = uint(r) | (uint(g) << 8) | (uint(b) << 16) | (uint(a) << 24);
        packedColor = BlendFog(packedColor, depth24);
        r = int(packedColor & 0x3FU);
        g = int((packedColor >> 8) & 0x3FU);
        b = int((packedColor >> 16) & 0x3FU);
        a = int((packedColor >> 24) & 0x1FU);
    }

    outColor = vec4(float(r) / 63.0, float(g) / 63.0, float(b) / 63.0, float(a) / 31.0);
}
