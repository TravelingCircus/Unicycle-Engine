#version 460 core

#extension GL_EXT_scalar_block_layout : require

layout(set = 0, binding = 2) uniform Global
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
    uint albedo_tex_index;
};

layout(set = 1, binding = 0, scalar) readonly buffer DrawDataBuffer
{
    DrawData[] data;
} g_DrawData;

layout(location = 0) in vec3 position_obj;
layout(location = 1) in vec2 uv_in;

layout(location = 0) out vec2 vUV;
layout(location = 1) flat out uint vAlbedoTexIndex;

void main()
{
    DrawData draw = g_DrawData.data[gl_DrawID];

    gl_Position =
        global.view_projection_matrix *
        draw.model_mat *
        vec4(position_obj, 1.0);

    vUV = uv_in;
    vAlbedoTexIndex = draw.albedo_tex_index;
}