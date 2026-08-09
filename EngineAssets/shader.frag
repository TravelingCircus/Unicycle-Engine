#version 460 core

#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_scalar_block_layout : require

layout(set = 0, binding = 0) uniform texture2D g_Textures[];
layout(set = 0, binding = 1) uniform sampler   g_Samplers[];

layout(set = 1, binding = 0) uniform Global
{
	mat4 projection_view_matrix;
	vec3 camera_position_world;
	float time_seconds;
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
    uint light_count;
    uint first_light_index;
    uint __padding[1];
};

layout(set = 1, binding = 1, scalar) readonly buffer DrawDataBuffer
{
    DrawData[] data;
} g_DrawData;

struct Light
{
	uint Type;
	float Radius;
	float InnerAngle;
	float OuterAngle;
	vec4 Position;
	vec3 Direction;
	uint ShadowMapIndex;
	vec4 Color;
	mat4 ShadowMapPVMatrix;
};

layout(set = 1, binding = 2, scalar) readonly buffer LightBuffer
{
    Light[] lights;
} g_Lights;

layout(set = 1, binding = 3, scalar) readonly buffer LightIndexBuffer
{
    uint[] indices;
} g_LightIndices;

layout(set = 2, binding = 0) uniform sampler2DShadow g_ShadowAtlas;

layout(location = 0) in vec3 position_world;
layout(location = 1) in vec3 normal_world;
layout(location = 2) in vec3 vertex_color;
layout(location = 3) in vec2 uv;
layout(location = 4) flat in uint draw_id;
layout(location = 5) flat in uint vertex_id;

layout(location = 0) out vec4 outColor;
layout(location = 1) out uint outEntityId;

const uint ShadowAtlasTileSize = 4;

void main()
{
    DrawData draw = g_DrawData.data[draw_id];
    const uint nearest_sampler_index = 1;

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
            vec3 V = normalize(global.camera_position_world - position_world);

            vec3 light = vec3(0.15); // ambient

            for (uint l = 0; l < draw.light_count; l++)
            {
                uint lightIndex = g_LightIndices.indices[draw.first_light_index + l];
                Light source = g_Lights.lights[lightIndex];

                vec3 L;
                float attenuation = 1.0;

                if (source.Type == 0) // Directional
                {
                    L = normalize(-source.Direction.xyz);
                }
                else
                {
                    vec3 lightVector = source.Position.xyz - position_world;
                    float distanceToLight = length(lightVector);
                    L = lightVector / max(distanceToLight, 0.001);

                    float radius = source.Radius;

                    // smooth radius falloff
                    float falloff = clamp(1.0 - distanceToLight / radius, 0.0, 1.0);
                    attenuation = falloff * falloff;

                    if (source.Type == 2) // Spot
                    {
                        float theta = dot(-L, normalize(source.Direction.xyz));

                        float intensity = smoothstep(
                            source.OuterAngle,
                            source.InnerAngle,
                            theta);

                        vec4 lightSpacePosition = source.ShadowMapPVMatrix * vec4(position_world, 1);
                        lightSpacePosition /= lightSpacePosition.w;
                        vec2 shadowUV = lightSpacePosition.xy * 0.5 + 0.5;

                        vec2 offset;
                        offset.x = float(source.ShadowMapIndex % ShadowAtlasTileSize) / float(ShadowAtlasTileSize);
                        offset.y = float(source.ShadowMapIndex / ShadowAtlasTileSize) / float(ShadowAtlasTileSize);

                        shadowUV = offset + (shadowUV / float(ShadowAtlasTileSize));

                        float shadow = texture(g_ShadowAtlas, vec3(shadowUV, lightSpacePosition.z)).r;

                        attenuation = attenuation * intensity * shadow;
                    }
                }

                float NdotL = max(dot(N, L), 0.0);

                vec3 diffuse = source.Color.rgb * NdotL;

                vec3 H = normalize(V + L);
                float NdotH = max(dot(N, H), 0.0);

                float shininess = 2.0;
                vec3 specular = source.Color.rgb * pow(NdotH, shininess);

                light += (diffuse + specular) * source.Color.a * attenuation;
            }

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
    else if (draw.shaderType == 4) // Gizmos
    {
        float light = (dot(normalize(vec3(0.3, 1, 0.3)), normal_world)+2)/2;
        vec3 final = draw.color.rgb*light;
        outColor = vec4(final, draw.color.a);
        outEntityId = draw.entity_id;
    }
    else
    {
        outColor = draw.color;
        outEntityId = draw.entity_id;
    }
}