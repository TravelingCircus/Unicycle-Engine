#version 460 core

#extension GL_EXT_scalar_block_layout : require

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
    vec4 colour;
    uint albedo_tex_index;
    uint entity_id;
    uint __padding[2];
};

layout(set = 1, binding = 1, scalar) readonly buffer DrawDataBuffer
{
    DrawData[] data;
} g_DrawData;

layout(location = 0) in vec3 position_world;
layout(location = 1) in vec3 color_in;

layout(location = 0) out vec3 color_out;

void main()
{
    gl_Position =
        global.view_projection_matrix *
        vec4(position_world, 1.0);

    color_out = color_in;
}