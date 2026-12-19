#version 460

layout (location = 0) in vec4 inPos;
layout (location = 1) in vec3 inUV;
layout (location = 2) in vec4 inColor;
layout (location = 3) in uint inFlags;

layout (location = 0) out vec3 outUV;
layout (location = 1) out vec4 outColor;
layout (location = 2) flat out uint outFlags;

void main()
{
    outUV = inUV;
    outColor = inColor;
    outFlags = inFlags;
    gl_Position = inPos;
}
