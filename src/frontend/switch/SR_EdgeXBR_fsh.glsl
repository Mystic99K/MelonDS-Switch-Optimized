#version 460

layout (location = 0) out vec4 outColor;

layout (location = 0) in vec2 inUV;
layout (location = 1) in vec4 inColor;
layout (location = 2) in vec3 coolTransparency;

layout (binding = 0) uniform sampler2D inTexture;

float luma(vec3 c)
{
    return dot(c, vec3(0.299, 0.587, 0.114));
}

void main()
{
    vec2 texSize = vec2(textureSize(inTexture, 0));
    vec2 invSize = 1.0 / texSize;

    vec2 texel = inUV * texSize;
    vec2 tc = (floor(texel) + 0.5) * invSize;
    vec2 fp = fract(texel) - 0.5; // [-0.5, 0.5)

    // 3x3 neighborhood around texel center
    vec3 A = texture(inTexture, tc + vec2(-invSize.x, -invSize.y)).rgb;
    vec3 B = texture(inTexture, tc + vec2( 0.0,       -invSize.y)).rgb;
    vec3 C = texture(inTexture, tc + vec2( invSize.x, -invSize.y)).rgb;
    vec3 D = texture(inTexture, tc + vec2(-invSize.x,  0.0      )).rgb;
    vec4 E4 = texture(inTexture, tc);
    vec3 E = E4.rgb;
    vec3 F = texture(inTexture, tc + vec2( invSize.x,  0.0      )).rgb;
    vec3 G = texture(inTexture, tc + vec2(-invSize.x,  invSize.y)).rgb;
    vec3 H = texture(inTexture, tc + vec2( 0.0,        invSize.y)).rgb;
    vec3 I = texture(inTexture, tc + vec2( invSize.x,  invSize.y)).rgb;

    // Select active quadrant neighbors by mirroring into (+x, +y)
    bool left = fp.x < 0.0;
    bool top  = fp.y < 0.0;

    vec3 nH   = left ? D : F;
    vec3 nV   = top  ? B : H;
    vec3 oH   = left ? F : D;
    vec3 oV   = top  ? H : B;
    vec3 nC   = top  ? (left ? A : C) : (left ? G : I);
    vec3 nHV1 = top  ? (left ? G : I) : (left ? A : C);
    vec3 nHV2 = top  ? (left ? C : A) : (left ? I : G);

    float lE   = luma(E);
    float lH   = luma(nH);
    float lV   = luma(nV);
    float lOH  = luma(oH);
    float lOV  = luma(oV);
    float lC   = luma(nC);
    float lHV1 = luma(nHV1);
    float lHV2 = luma(nHV2);

    // YUV-luma 45-degree diagonal edge detection (xBR-lite)
    float edgeCostN = abs(lH - lV) + 0.5 * (abs(lH - lHV1) + abs(lV - lHV2));
    float edgeCostE = abs(lE - lC) + 0.5 * (abs(lE - lOH) + abs(lE - lOV));
    float contrast  = max(abs(lE - lH), abs(lE - lV));

    float diagConf = clamp((edgeCostE - edgeCostN) / (edgeCostE + edgeCostN + 0.05), 0.0, 1.0);
    diagConf *= smoothstep(0.02, 0.12, contrast);

    // Anti-aliased diagonal cut across the active quadrant
    vec2 afp = abs(fp);
    float aa = max(length(fwidth(texel)), 0.01);
    float diagBlend = smoothstep(-aa * 0.5, aa * 0.5, afp.x + afp.y - 0.5) * diagConf;

    vec3 diagColor = 0.5 * (nH + nV);
    vec3 color = mix(E, diagColor, diagBlend);

    outColor = vec4(color, E4.a) * inColor;
    outColor.a *= clamp(sqrt(coolTransparency.x), coolTransparency.y, coolTransparency.z);
}
