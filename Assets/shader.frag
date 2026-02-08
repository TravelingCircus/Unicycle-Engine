#version 460 core

#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_scalar_block_layout : require

layout(set = 0, binding = 0) uniform texture2D g_Textures[];
layout(set = 0, binding = 1) uniform sampler   g_Samplers[];

layout(set = 0, binding = 2) uniform Global
{
    mat4 view;
    mat4 proj;
    vec3 cam_pos_world;
    float padding;
} global;

struct DrawData
{
    mat4 model_mat;
    u32 albedo_tex_index;
    u32 normal_tex_index;
    u32 detail_tex_index;
}

layout(set = 1, binding = 0, scalar) readonly buffer DrawData
{
    DrawData[] data;
} g_DrawData;

layout(location = 0) in vec3 position_world;
layout(location = 1) in vec2 uv;

layout(location = 0) out vec4 outColor;

const float PI = 3.14159265359;

float normal_distribution(vec3 N, vec3 H, float a) //Trowbridge-Reitz GGX
{
    float a2     = a*a;
    float NdotH  = max(dot(N, H), 0.0);
    float NdotH2 = NdotH*NdotH;

    float nom    = a2;
    float denom  = (NdotH2 * (a2 - 1.0) + 1.0);
    denom        = PI * denom * denom;

    return nom / denom;
}

float schlick_ggx(float NdotV, float k)
{
    float nom   = NdotV;
    float denom = NdotV * (1.0 - k) + k;
    return nom / denom;
}

float geometry(vec3 N, vec3 V, vec3 L, float k)
{
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    float ggx1 = schlick_ggx(NdotV, k);
    float ggx2 = schlick_ggx(NdotL, k);

    return ggx1 * ggx2;
}

vec3 fresnel(float cosTheta, vec3 F0)
{
    return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

void main()
{
    //----HARDCODED-LIGHT----//

    vec3 light_dir_world = normalize(vec3(0.2, 1, 0.4));
    vec3 light_col = vec3(1, 0.9, 0.8);

    vec3 normal = normalize(normal_world);
    vec3 tangent = normalize(tangent_world);
    vec3 bitangent = normalize(bitangent_world);
    mat3x3 tangent_to_world = mat3x3(tangent, bitangent, normal);

    vec3 view_dir_world = normalize(global.cam_pos_world - position_world);
    vec3 half_vector_world = normalize(view_dir_world + light_dir_world);

    //----NORMAL-MAPPING----//

    vec4 packed_normal = texture(normal_tex, uv);
    packed_normal.x *= packed_normal.w;
    normal.xy = packed_normal.xy * 2 - 1;
    normal.z = sqrt(1 - clamp(dot(normal.xy, normal.xy), 0, 1));
    normal = normalize(tangent_to_world * normal);
    float NdotL = max(dot(normal, light_dir_world), 0.0);

    //----LIGHTING----//

    if (texture(albedo_tex, uv).a < 1) discard;
    vec3 surface_color = texture(albedo_tex, uv).rgb;
    vec3 metal_roughness = texture(metal_tex, uv).rgb;
    float roughness = metal_roughness.g;
    float metallness = metal_roughness.b;

    float normal_dirstribution = normal_distribution(normal, half_vector_world, roughness);
    float geometry = geometry(normal, view_dir_world, light_dir_world, roughness);
    vec3 base_fresnel = mix(vec3(0.04), surface_color.rgb, metallness);
    vec3 fresnel = fresnel(max(dot(half_vector_world, view_dir_world), 0.0), base_fresnel);

    vec3 numerator = normal_dirstribution * geometry * fresnel;
    float denominator = 4.0 * max(dot(normal, view_dir_world), 0.0) * NdotL + 0.0001;
    vec3 specular = numerator / denominator;

    vec3 kS = fresnel;
    vec3 kD = vec3(1.0) - kS;
    kD *= 1.0 - metallness;
    vec3 light = (kD * surface_color / PI + specular) * light_col * NdotL;

    vec3 color = vec3(0.03) * surface_color + light * 5;

    color = color / (color + vec3(1.0));

    outColor = vec4(color, 1.0);
}