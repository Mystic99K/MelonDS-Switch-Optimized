#version 460

layout (location = 0) out vec4 outColor;

layout (location = 0) in vec2 inUV;
layout (location = 1) in vec4 inColor;
layout (location = 2) in vec3 coolTransparency;

layout (binding = 0) uniform sampler2D inTexture;

void main()
{
    vec2 texSize = vec2(textureSize(inTexture, 0));
    vec2 texel = inUV * texSize;
    vec2 p = texel - 0.5;
    vec2 f = fract(p);

    // Screen-space texel footprint for anti-aliased pixel boundaries
    vec2 fw = max(fwidth(texel), vec2(1e-5));
    vec2 weight = clamp((f - 0.5) / fw + 0.5, 0.0, 1.0);

    vec2 sharpUV = (floor(p) + 0.5 + weight) / texSize;
    vec4 color = texture(inTexture, sharpUV);

    outColor = color * inColor;
    outColor.a *= clamp(sqrt(coolTransparency.x), coolTransparency.y, coolTransparency.z);
}
