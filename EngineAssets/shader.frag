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
    vec4 colour;
    uint albedo_tex_index;
    uint entity_id;
    uint __padding[2];
};

layout(set = 1, binding = 1, scalar) readonly buffer DrawDataBuffer
{
    DrawData[] data;
} g_DrawData;

layout(location = 0) in vec3 normal_world;
layout(location = 1) in vec2 vUV;
layout(location = 2) flat in uint draw_id;

layout(location = 0) out vec4 outColor;
layout(location = 1) out uint outEntityId;

void main()
{
    DrawData draw = g_DrawData.data[draw_id];
    const uint nearest_sampler_index = 1;

    const vec3 light_dir_world = normalize(vec3(0.3, 1, 0.3));

    vec4 albedo = texture(
        sampler2D(
            g_Textures[nonuniformEXT(draw.albedo_tex_index)],
            g_Samplers[nearest_sampler_index]
        ),
        vUV
    );

    albedo = draw.colour * albedo;
    float light = (dot(light_dir_world, normal_world)+2)/3;
    vec3 final = albedo.rgb*light;
    final = pow(final, vec3(1/2.2));
    outColor = vec4(final, albedo.a);

    outEntityId = draw.entity_id;
}