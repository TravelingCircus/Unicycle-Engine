#version 460 core

#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_scalar_block_layout : require

layout(set = 0, binding = 0) uniform texture2D g_Textures[];
layout(set = 0, binding = 1) uniform sampler   g_Samplers[];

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

layout(location = 0) in vec3 position_world;
layout(location = 1) in vec3 normal_world;
layout(location = 2) in vec3 vertex_color;
layout(location = 3) in vec2 uv;
layout(location = 4) flat in uint draw_id;
layout(location = 5) flat in uint vertex_id;

layout(location = 0) out vec4 outColor;
layout(location = 1) out uint outEntityId;

void main()
{
    DrawData draw = g_DrawData.data[draw_id];
    const uint nearest_sampler_index = 1;

    const vec3 light_dir_world = normalize(vec3(0.3, 1, 0.3));

    if (draw.shaderType == 0) // Lit
    {
        vec4 albedo = texture(
            sampler2D(
                g_Textures[nonuniformEXT(draw.albedo_tex_index)],
                g_Samplers[nearest_sampler_index]),
            uv);

        albedo = draw.color * albedo;

        bool emissive = max(albedo.r, max(albedo.g, albedo.b)) > 1.0;

        if (emissive)
        {
            outColor = albedo;
        }
        else
        {
            vec3 N = normalize(normal_world);
            vec3 L = normalize(-global.dir_light_direction_world);
            vec3 V = normalize(global.camera_position_world - position_world);
            vec3 H = normalize(L + V);

            vec3 ambient = vec3(0.25);
            float NdotL = max(dot(N, L), 0.0);
            vec3 diffuse = NdotL * global.dir_light_color.rgb;
            float NdotH = max(dot(N, H), 0.0);
            float shininess = 1.0;
            vec3 specular = pow(NdotH, shininess) * global.dir_light_color.rgb;
            vec3 light = ambient + (diffuse + specular) * global.dir_light_color.a;

            outColor = vec4(albedo.rgb * light, albedo.a);
        }

        outEntityId = draw.entity_id;
    }
    else if (draw.shaderType == 1) // Unlit
    {
        vec4 albedo = texture(
            sampler2D(
                g_Textures[nonuniformEXT(draw.albedo_tex_index)],
                g_Samplers[nearest_sampler_index]
            ),
            uv
        );

        outColor = albedo * draw.color;
        outEntityId = draw.entity_id;
    }
    else if (draw.shaderType == 2) // Debug Lines
    {
        float alpha = uv.y;
        outColor = vec4(draw.color.rgb * vertex_color, alpha);
        outEntityId = vertex_id;
    }
    else if (draw.shaderType == 3) // Silhouette
    {
        outColor = vec4(1,1,1,1);
        outEntityId = draw.entity_id;
    }
    else
    {
        outColor = draw.color;
        outEntityId = draw.entity_id;
    }
}