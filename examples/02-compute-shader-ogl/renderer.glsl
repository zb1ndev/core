#version 460 core

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
layout(rgba16f, binding = 0) uniform writeonly image2D image_output;

const float tan_half_fov    = 1.0;
const vec3 camera_position  = vec3(0.0, 1.5,  0.0);
const vec3 camera_forward   = vec3(0.0, 0.0, -1.0);
const vec3 camera_right     = vec3(1.0, 0.0,  0.0);
const vec3 camera_up        = vec3(0.0, 1.0,  0.0);

vec3 get_pixel_direction(vec2 pixel_coord) {

    ivec2 size   = imageSize(image_output);
    vec2 ndc     = ((pixel_coord + 0.5) / vec2(size)) * 2.0 - 1.0;
    float aspect = float(size.x) / float(size.y);

    vec3 result = camera_forward
        + ndc.x * aspect * tan_half_fov * camera_right
        + ndc.y * tan_half_fov * camera_up;
 
    return normalize(result);

}

const vec3  sphere_center = vec3(0.0, 2.0, -5.0);
const float sphere_radius = 1.0;
const float ground_y      = 0.0;
const float sky_y         = 500.0;

vec3 get_sky_color(float y) {

    float h = clamp((y - ground_y) / (sky_y - ground_y), 0.0, 1.0);
    float sky_t = pow(h, 0.45);
    vec3 horizon_color = vec3(0.85, 0.90, 0.95); // Hazy white-blue at horizon
    vec3 zenith_color  = vec3(0.15, 0.45, 0.95); // Deep blue straight up

    return mix(horizon_color, zenith_color, sky_t);

}

vec3 sample_contribution(vec3 point, float step_size, out bool hit) {

    hit = false;
    vec3 to_point = point - sphere_center;

    if (dot(to_point, to_point) <= (sphere_radius * sphere_radius)) {
        hit = true;
        return vec3(1.0, 1.0, 1.0);
    }
    
    float terrain_y = ground_y
                    + 1.2 * sin(point.x * 0.15) * cos(point.z * 0.15)
                    + 0.5 * sin(point.x * 0.35 + point.z * 0.25);

    if (point.y <= terrain_y) {
        hit = true;
        return vec3(0.3, 0.3, 0.3) * clamp(0.7 + 0.3 * (terrain_y - ground_y), 0.4, 1.3);
    }

    if (point.y >= sky_y) {
        hit = true;
        return get_sky_color(point.y) * 0.75;
    }

    const float atmosphere_density = 0.0015;
    return get_sky_color(point.y) * atmosphere_density * step_size;

}

vec3 contribution_accumulate(vec2 pixel_coord) {

    bool hit                = false;
    float current_step      = 0.0;
    const float step_size   = 0.1;

    vec3 point              = camera_position;
    vec3 result             = vec3(0.0, 0.0, 0.0);
    vec3 direction          = get_pixel_direction(pixel_coord);

    for (int i = 0; i < 1100; i++) {

        point += (direction * current_step);
        result += sample_contribution(point, step_size, hit);
        current_step += step_size;
        
        if (hit == true) 
            break;
    
    }

    if (hit == false)
        result += get_sky_color(point.y) * 0.75;
    return result;

}

void main() {

    ivec2 texel_coord   = ivec2(gl_GlobalInvocationID.xy);
    ivec2 size          = imageSize(image_output);
    vec3 pixel_color    = vec3(0.0, 0.0, 0.0);

    if (any(greaterThanEqual(texel_coord, size)))
        return;

    pixel_color = contribution_accumulate(texel_coord);
    imageStore(image_output, texel_coord, vec4(pixel_color, 1.0));

}