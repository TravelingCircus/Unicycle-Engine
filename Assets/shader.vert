#version 460 core

layout(set = 0, binding = 2) uniform Global
{
    mat4 view;
    mat4 proj;
    vec3 cam_pos_world;
    float padding;
} global;

layout(set = 1, binding = 1, scalar) readonly buffer Objects
{
    mat4[] model_mats;
} g_Objects;

layout(location = 0) in vec3 position_obj;
layout(location = 1) in vec2 uv_in;

layout(location = 0) out vec3 position_world;
layout(location = 1) out vec2 uv_out;

void main()
{
    mat4 object_to_clip = global.proj * global.view * object.model;
    gl_Position = object_to_clip * vec4(position_obj, 1.0);
    position_world = (object.model * vec4(position_obj, 1.0)).xyz;

    mat3 normal_matrix = transpose(inverse(mat3(object.model)));
    mat3 model_matrix_linear = mat3(object.model);

    vec3 n_w = normalize(normal_matrix * normal_obj);
    vec3 t_w = normalize(model_matrix_linear * tangent_obj.xyz);

    t_w = normalize(t_w - dot(t_w, n_w) * n_w);

    vec3 b_w = normalize(cross(n_w, t_w) * tangent_obj.w);

    normal_world    = n_w;
    tangent_world   = t_w;
    bitangent_world = b_w;

    uv = uv_in;
}