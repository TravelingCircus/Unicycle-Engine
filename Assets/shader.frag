#version 460 core

#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_scalar_block_layout : require

layout(set = 0, binding = 0) uniform texture2D g_Textures[];
layout(set = 0, binding = 1) uniform sampler   g_Samplers[];

layout(set = 1, binding = 0) uniform Global
{
	mat4 view_matrix;
	mat4 projection_matrix;
	mat4 view_projection_matrix;
	vec3 camera_world_position;
	float time_seconds;
} global;

struct DrawData
{
    mat4 model_mat;
    vec4 Colour;
    uint albedo_tex_index;
    uint __padding[3];
};

layout(set = 1, binding = 1, scalar) readonly buffer DrawDataBuffer
{
    DrawData[] data;
} g_DrawData;

layout(location = 0) in vec2 vUV;
layout(location = 1) flat in uint draw_id;

layout(location = 0) out vec4 outColor;

void main()
{
    DrawData draw = g_DrawData.data[draw_id];
    const uint linear_sampler_index = 0;

    vec4 albedo = texture(
        sampler2D(
            g_Textures[nonuniformEXT(draw.albedo_tex_index)],
            g_Samplers[linear_sampler_index]
        ),
        vUV
    );

    outColor = draw.Colour * albedo;
}