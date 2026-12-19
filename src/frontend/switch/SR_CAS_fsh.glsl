#version 460

layout (location = 0) out vec4 outColor;

layout (location = 0) in vec2 inUV;
layout (location = 1) in vec4 inColor;
layout (location = 2) in vec3 coolTransparency;

layout (binding = 0) uniform sampler2D inTexture;

void main()
{
    vec2 invSize = 1.0 / vec2(textureSize(inTexture, 0));

    // 5-tap cross neighborhood
    vec4 c = texture(inTexture, inUV);
    vec3 n = texture(inTexture, inUV + vec2(0.0, -invSize.y)).rgb;
    vec3 s = texture(inTexture, inUV + vec2(0.0,  invSize.y)).rgb;
    vec3 w = texture(inTexture, inUV + vec2(-invSize.x, 0.0)).rgb;
    vec3 e = texture(inTexture, inUV + vec2( invSize.x, 0.0)).rgb;

    // Local neighborhood min/max for contrast-adaptive weight and anti-ringing clamp
    vec3 mn = min(c.rgb, min(min(n, s), min(w, e)));
    vec3 mx = max(c.rgb, max(max(n, s), max(w, e)));

    vec3 rcpMx = 1.0 / max(mx, vec3(1e-5));
    vec3 amp = sqrt(clamp(min(mn, 1.0 - mx) * rcpMx, 0.0, 1.0));

    // FidelityFX CAS-inspired sharpening peak (sharpness = 0.8)
    const float peak = -1.0 / mix(8.0, 5.0, 0.8);
    vec3 weight = amp * peak;

    // Directional edge-aware modulation
    const vec3 lumaW = vec3(0.299, 0.587, 0.114);
    float lN = dot(n, lumaW);
    float lS = dot(s, lumaW);
    float lW = dot(w, lumaW);
    float lE = dot(e, lumaW);

    float gradH = abs(lW - lE);
    float gradV = abs(lN - lS);
    float edgeDir = clamp((gradH - gradV) / (gradH + gradV + 1e-4), -0.5, 0.5);
    float wH = 1.0 + edgeDir * 0.35;
    float wV = 1.0 - edgeDir * 0.35;

    vec3 num = c.rgb + weight * ((n + s) * wV + (w + e) * wH);
    vec3 den = 1.0 + weight * (2.0 * (wV + wH));
    vec3 sharpened = clamp(num / den, mn, mx);

    outColor = vec4(sharpened, c.a) * inColor;
    outColor.a *= clamp(sqrt(coolTransparency.x), coolTransparency.y, coolTransparency.z);
}
