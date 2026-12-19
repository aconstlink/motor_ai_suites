#pragma once

namespace sample {
constexpr char const *planet_source=R"(
config planet_orbit {
    vertex_shader {
        in vec3_t pos : position ; out vec4_t pos : position ; out vec2_t screen : texcoord0 ;
        void main() { out.screen = in.pos.xy ; out.pos = vec4_t( in.pos.xy, 0.0, 1.0 ) ; }
    }
    pixel_shader {
        in vec2_t screen : texcoord0 ; out vec4_t color : color ;
        vec4_t u_orbit ; vec4_t u_sky ;
        void main() {
            vec2_t xy = in.screen * vec2_t( u_orbit.x, 1.0 ) / ( u_orbit.z * min( 1.0, u_orbit.x ) ) ;
            float_t r = length( xy ) ;
            vec3_t sun = normalize( vec3_t( -sin( u_sky.y ), 0.35, cos( u_sky.y ) ) ) ;
            float_t star = fract( sin( dot( floor( xy * 320.0 ), vec2_t( 17.31, 61.73 ) ) ) * 4317.1 ) ;
            vec3_t col = vec3_t( 0.005, 0.009, 0.021 ) + vec3_t( 0.65, 0.78, 0.94 ) * smoothstep( 0.9988, 1.0, star ) ;
            if( r < 1.0 ) {
                vec3_t n = vec3_t( xy, sqrt( max( 0.0, 1.0 - r*r ) ) ) ;
                float_t c = cos( u_orbit.y ) ; float_t s = sin( u_orbit.y ) ;
                vec3_t p = vec3_t( c*n.x+s*n.z, n.y, c*n.z-s*n.x ) ;
                float_t h = snoise_3d( p * 2.45 ) + 0.50 * snoise_3d( p * 5.2 ) + 0.20 * snoise_3d( p * 13.0 ) + 0.07 * snoise_3d( p * 37.0 ) ;
                float_t rock = 1.0 - abs( snoise_3d( p * 34.0 ) ) ;
                vec3_t water = mix( vec3_t( 0.018, 0.076, 0.20 ), vec3_t( 0.06, 0.48, 0.48 ), smoothstep( -0.30, 0.04, h ) ) ;
                vec3_t land = mix( vec3_t( 0.14, 0.30, 0.13 ), vec3_t( 0.54, 0.39, 0.23 ), smoothstep( 0.17, 0.65, h + 0.21*rock ) ) ;
                land *= 0.72 + 0.44 * rock ;
                vec3_t ground = mix( water, land, smoothstep( 0.025, 0.045, h ) ) ;
                float_t snow = smoothstep( 0.79, 0.95, abs( p.y ) + 0.12*h ) ;
                ground = mix( ground, vec3_t( 0.90, 0.94, 1.0 ), max( snow, smoothstep( 0.75, 0.95, h )*rock ) ) ;
                float_t light = max( dot( n, sun ), 0.0 ) ;
                col = ground * ( 0.12 + 3.4 * light ) ;
                float_t glint = pow( max( dot( reflect( -sun, n ), vec3_t( 0.0, 0.0, 1.0 ) ), 0.0 ), 58.0 ) ;
                col += vec3_t( 1.6, 1.35, 0.98 ) * glint * ( 1.0 - smoothstep( -0.01, 0.04, h ) ) ;
                vec3_t wind = p * 6.5 + vec3_t( u_orbit.w*0.023, 1.8*p.x*p.x, 0.0 ) ;
                float_t weather = snoise_3d( wind ) + 0.46*snoise_3d( wind*2.7 ) + 0.18*snoise_3d( wind*6.4 ) ;
                float_t clouds = smoothstep( 0.84-u_sky.x, 1.19-u_sky.x, weather ) * min( 1.0, 5.0*u_sky.x ) ;
                col = mix( col, vec3_t( 0.90, 0.93, 0.98 ) * ( 0.14 + 3.7*light ), clouds ) ;
                col += vec3_t( 0.09, 0.55, 1.05 ) * pow( 1.0-n.z, 3.4 ) * ( 0.13 + light ) ;
            } else {
                col += vec3_t( 0.11, 0.60, 1.15 ) * exp( -85.0*(r-1.0) ) * ( 0.1 + max( dot( xy/r, sun.xy ), 0.0 ) ) ;
            }
            out.color = vec4_t( col, 1.0 ) ;
        }
    }
})";
}
