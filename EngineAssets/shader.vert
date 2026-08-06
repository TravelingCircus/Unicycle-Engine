#version 460 core

#extension GL_EXT_scalar_block_layout : require

layout(set = 1, binding = 0) uniform Global
{
	mat4 view_matrix;
	mat4 projection_matrix;
	mat4 projection_view_matrix;
	vec3 camera_position_world;
	float time_seconds;
	vec4 dir_light_color;
	vec3 dir_light_direction_world;
} global;

struct DrawData
{
    mat4 model_mat;
    mat4 normal_mat;
    vec4 color;
    uint albedo_tex_index;
    uint normal_map_tex_index;
    uint detail_map_tex_index;
    uint entity_id;
    uint shaderType;
    uint __padding[3];
};

layout(set = 1, binding = 1, scalar) readonly buffer DrawDataBuffer
{
    DrawData[] data;
} g_DrawData;

layout(location = 0) in vec3 position_obj;
layout(location = 1) in vec3 normal_obj;
layout(location = 2) in vec3 vertex_color_in;
layout(location = 3) in vec2 uv_in;

layout(location = 0) out vec3 position_world;
layout(location = 1) out vec3 normal_world;
layout(location = 2) out vec3 vertex_color_out;
layout(location = 3) out vec2 uv_out;
layout(location = 4) flat out uint draw_id;
layout(location = 5) flat out uint vertex_id;

void main()
{
    draw_id = gl_InstanceIndex;
    DrawData draw = g_DrawData.data[draw_id];

    position_world = (draw.model_mat * vec4(position_obj, 1.0)).xyz;
    gl_Position = global.projection_view_matrix * vec4(position_world, 1);

    normal_world = normalize(mat3(draw.normal_mat) * normal_obj);

    vertex_color_out = vertex_color_in;
    uv_out = uv_in;

    vertex_id = floatBitsToUint(uv_in.x);
}