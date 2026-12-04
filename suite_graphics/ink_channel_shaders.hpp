#pragma once

// Coordinates are cell-centred; velocities are measured in cells per simulation tick.
// The mask stores fluid occupancy and signed distance; divergence also stores face flags.
namespace ink
{
constexpr char mask_pass[] = R"(
    vec2_t p = in.uv ;
    float_t sd = min( p.y - 0.26, 0.74 - p.y ) ;
    float_t wedge = max( p.x - 0.32, abs( p.y - 0.5 ) * 0.9 - ( p.x - 0.19 ) * 0.68 ) ;
    sd = min( sd, wedge ) ;
    sd = min( sd, length( p - vec2_t( 0.48, 0.58 ) ) - 0.052 ) ;
    sd = min( sd, length( p - vec2_t( 0.62, 0.415 ) ) - 0.061 ) ;
    sd = min( sd, length( p - vec2_t( 0.77, 0.548 ) ) - 0.041 ) ;
    float_t wet = 0.0 ;
    if( sd >= 0.0 ) wet = 1.0 ;
    out.color = vec4_t( 0.0, 0.0, wet, sd ) ;
)";

constexpr char init_pass[] = R"(
    vec2_t p = in.uv ;
    float_t wet = rt_texture( mask_tex, p ).z ;
    float_t wave = 0.016 * sin( 23.0 * p.x ) ;
    float_t d0 = 0.4 * exp( -100.0 * abs( p.y - 0.545 - wave ) ) ;
    float_t d1 = 0.4 * exp( -110.0 * abs( p.y - 0.455 + wave ) ) ;
    out.color = vec4_t( 1.25, 0.0, d0, d1 ) * wet ;
)";

constexpr char advect_pass[] = R"(
    vec2_t p = in.uv ;
    vec2_t p_r = vec2_t( min( 1.0 - h * 0.5, p.x + h ), p.y ) ;
    vec2_t p_l = vec2_t( max( h * 0.5, p.x - h ), p.y ) ;
    vec2_t p_t = p + dy ; vec2_t p_b = p - dy ;
    vec2_t vel = rt_texture( state_tex, p ).xy ;
    vec2_t back = clamp( p - vel * h, vec2_t( 0.5 * h, 0.5 * h ), vec2_t( 1.0 - 0.5 * h, 1.0 - 0.5 * h ) ) ;
    vec2_t cell = back * 256.0 - 0.5 ;
    vec2_t base = ( floor( cell ) + 0.5 ) * h ;
    vec2_t base_x = base + dx ; vec2_t base_y = base + dy ; vec2_t base_xy = base_x + dy ;
    vec2_t f = fract( cell ) ;
    vec4_t a = mix( rt_texture( state_tex, base ), rt_texture( state_tex, base_x ), f.x ) ;
    vec4_t b = mix( rt_texture( state_tex, base_y ), rt_texture( state_tex, base_xy ), f.x ) ;
    vec4_t s = mix( a, b, f.y ) ;
    float_t wave = 0.031 * sin( clock_s * 2.3 ) + 0.012 * sin( clock_s * 5.7 ) ;
    float_t a0 = exp( -85.0 * abs( p.y - 0.54 - wave ) ) ;
    float_t a1 = exp( -95.0 * abs( p.y - 0.458 + wave ) ) ;
    vec2_t v = s.xy ;
    vec2_t dye = s.zw * 0.999 ;
    if( p.x < 0.035 ) {
        v = vec2_t( 1.25 + 0.9 * ( a0 + a1 ), 0.2 * sin( clock_s * 3.0 ) ) ;
        dye = vec2_t( a0, a1 ) ;
    }
    vec2_t dp = p - brush.xy ;
    float_t force = exp( -dot( dp, dp ) * 1250.0 ) ;
    v = v + brush.zw * force ;
    dye = min( vec2_t( 1.0, 1.0 ), dye + vec2_t( 0.15, 0.09 ) * min( 1.0, length( brush.zw ) ) * force ) ;
    float_t wet = rt_texture( mask_tex, p ).z ;
    float_t right = rt_texture( mask_tex, p_r ).z ;
    float_t top = rt_texture( mask_tex, p_t ).z ;
    out.color = vec4_t( clamp( v.x, -3.0, 3.0 ) * right, clamp( v.y, -3.0, 3.0 ) * top, dye ) * wet ;
)";

constexpr char divergence_pass[] = R"(
    vec2_t p = in.uv ;
    vec2_t p_r = vec2_t( min( 1.0 - h * 0.5, p.x + h ), p.y ) ;
    vec2_t p_l = vec2_t( max( h * 0.5, p.x - h ), p.y ) ;
    vec2_t p_t = p + dy ; vec2_t p_b = p - dy ;
    vec2_t v = rt_texture( flow_tex, p ).xy ;
    float_t left = rt_texture( flow_tex, p_l ).x ;
    float_t bottom = rt_texture( flow_tex, p_b ).y ;
    float_t wet = rt_texture( mask_tex, p ).z ;
    float_t r = rt_texture( mask_tex, p_r ).z * wet ;
    float_t t = rt_texture( mask_tex, p_t ).z * wet ;
    float_t count = r + t + wet * ( rt_texture( mask_tex, p_l ).z + rt_texture( mask_tex, p_b ).z ) ;
    out.color = vec4_t( ( v.x - left + v.y - bottom ) * wet, r, t, 1.0 / max( count, 1.0 ) ) ;
)";

constexpr char pressure_pass[] = R"(
    vec2_t p = in.uv ;
    vec2_t p_r = vec2_t( min( 1.0 - h * 0.5, p.x + h ), p.y ) ;
    vec2_t p_l = vec2_t( max( h * 0.5, p.x - h ), p.y ) ;
    vec2_t p_t = p + dy ; vec2_t p_b = p - dy ;
    vec4_t d = rt_texture( div_tex, p ) ;
    float_t l = rt_texture( div_tex, p_l ).y ;
    float_t b = rt_texture( div_tex, p_b ).z ;
    float_t pressure = ( rt_texture( pressure_tex, p_l ).x * l + rt_texture( pressure_tex, p_r ).x * d.y
        + rt_texture( pressure_tex, p_b ).x * b + rt_texture( pressure_tex, p_t ).x * d.z - d.x ) * d.w ;
    if( p.x > 0.995 ) pressure = 0.0 ;
    out.color = vec4_t( pressure, 0.0, 0.0, 1.0 ) ;
)";

constexpr char project_pass[] = R"(
    vec2_t p = in.uv ;
    vec2_t p_r = vec2_t( min( 1.0 - h * 0.5, p.x + h ), p.y ) ;
    vec2_t p_l = vec2_t( max( h * 0.5, p.x - h ), p.y ) ;
    vec2_t p_t = p + dy ; vec2_t p_b = p - dy ;
    vec4_t s = rt_texture( flow_tex, p ) ;
    vec4_t d = rt_texture( div_tex, p ) ;
    float_t c = rt_texture( pressure_tex, p ).x ;
    float_t vx = ( s.x - rt_texture( pressure_tex, p_r ).x + c ) * d.y ;
    float_t vy = ( s.y - rt_texture( pressure_tex, p_t ).x + c ) * d.z ;
    out.color = vec4_t( vx, vy, s.zw ) ;
)";

constexpr char present_pass[] = R"(
    vec2_t uv = in.uv - 0.5 ;
    vec2_t p = vec2_t( uv.x * view_rect.x, uv.y * view_rect.y ) + 0.5 ;
    if( view_rect.z > 0.5 ) p = vec2_t( uv.y * view_rect.x, -uv.x * view_rect.y ) + 0.5 ;
    vec2_t pos = clamp( p, vec2_t( h, h ), vec2_t( 1.0 - h, 1.0 - h ) ) ;
    vec2_t cell = pos * 256.0 - 0.5 ;
    vec2_t base = ( floor( cell ) + 0.5 ) * h ;
    vec2_t base_x = base + dx ; vec2_t base_y = base + dy ; vec2_t base_xy = base_x + dy ;
    vec2_t f = fract( cell ) ;
    vec4_t a = mix( rt_texture( state_tex, base ), rt_texture( state_tex, base_x ), f.x ) ;
    vec4_t b = mix( rt_texture( state_tex, base_y ), rt_texture( state_tex, base_xy ), f.x ) ;
    vec4_t s = mix( a, b, f.y ) ;
    vec4_t m0 = mix( rt_texture( mask_tex, base ), rt_texture( mask_tex, base_x ), f.x ) ;
    vec4_t m1 = mix( rt_texture( mask_tex, base_y ), rt_texture( mask_tex, base_xy ), f.x ) ;
    float_t sd = mix( m0.w, m1.w, f.y ) ;
    float_t rim = exp( -abs( sd ) * 410.0 ) ;
    float_t speed = min( 1.0, length( s.xy ) * 0.45 ) ;
    vec3_t fluid = mix( vec3_t( 0.023, 0.068, 0.09 ), vec3_t( 0.045, 0.17, 0.19 ), speed ) ;
    fluid = mix( fluid, vec3_t( 0.15, 0.94, 0.81 ), smoothstep( 0.001, 0.43, s.z ) ) ;
    fluid = mix( fluid, vec3_t( 1.0, 0.42, 0.18 ), smoothstep( 0.001, 0.43, s.w ) ) ;
    fluid = fluid + vec3_t( 0.40, 0.38, 0.22 ) * min( 1.0, 5.0 * min( s.z, s.w ) ) ;
    vec3_t wall = mix( vec3_t( 0.105, 0.14, 0.16 ), vec3_t( 0.24, 0.31, 0.32 ), exp( -abs( sd ) * 22.0 ) ) ;
    vec3_t color = mix( wall, fluid, smoothstep( -0.0015, 0.0015, sd ) ) + vec3_t( 0.34, 0.40, 0.36 ) * rim ;
    out.color = vec4_t( color, 1.0 ) ;
)";
}
