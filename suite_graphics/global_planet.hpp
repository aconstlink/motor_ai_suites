#pragma once

#include <cmath>
#include <motor/std/string>
#include "terrain_flight_msl.hpp"

namespace sample {
// Shared by the CPU clearance sampler and the MSL vertex stage. Position is a
// unit world direction, so the terrain has neither a longitude seam nor poles.
#define MOTOR_PLANET_FIELD(T,I) \
    T height_m = -40.0 ; T relief = 1.0 ; T frequency = 3.2 ; \
    for( I octave = 0 ; octave < 7 ; octave = octave + 1 ) { \
        T px = (x-0.797866)*frequency*6.0 + 0.797866*frequency + 20099.31 ; T py = (y-0.425939)*frequency*6.0 + 0.425939*frequency + 20117.73 ; T pz = (z-0.426598)*frequency*6.0 + 0.426598*frequency + 20091.57 ; \
        T ix = floor(px) ; T iy = floor(py) ; T iz = floor(pz) ; \
        T fx = px-ix ; T fy = py-iy ; T fz = pz-iz ; \
        fx = fx*fx*(3.0-2.0*fx) ; fy = fy*fy*(3.0-2.0*fy) ; fz = fz*fz*(3.0-2.0*fz) ; \
        T noise_value = 0.0 ; \
        for( I corner = 0 ; corner < 8 ; corner = corner + 1 ) { \
            T cz = floor(T(corner)*0.25) ; T cy = floor(T(corner)*0.5)-2.0*cz ; T cx = T(corner)-2.0*cy-4.0*cz ; \
            T k = ix+cx + 37.0*(iy+cy) + 71.0*(iz+cz) ; \
            k = k-251.0*floor(k/251.0) ; k = k*k*17.0+k*43.0+79.0 ; k = k-251.0*floor(k/251.0) ; \
            T w = (1.0-fx+cx*(2.0*fx-1.0))*(1.0-fy+cy*(2.0*fy-1.0))*(1.0-fz+cz*(2.0*fz-1.0)) ; \
            noise_value = noise_value + w*(k/125.0-1.0) ; \
        } \
        if( octave == 0 ) { height_m = height_m + 1750.0*noise_value ; relief = max(0.0,noise_value+0.38) ; } \
        if( octave == 1 ) { height_m = height_m + relief*(1.0-abs(noise_value))*950.0 ; } \
        if( octave == 2 ) { height_m = height_m + relief*noise_value*420.0 ; } \
        if( octave == 3 ) { height_m = height_m + relief*(noise_value*135.0 + max(0.0,1.0-2.8*abs(noise_value))*min(175.0,max(0.0,height_m-420.0)*0.43)) ; } \
        if( octave == 4 ) { height_m = height_m + relief*noise_value*(34.0+min(55.0,max(0.0,height_m-540.0)*0.17)) ; } \
        if( octave == 5 ) { height_m = height_m + relief*noise_value*20.0 ; } \
        if( octave == 6 ) { height_m = height_m + relief*noise_value*6.0 ; } \
        frequency = frequency*2.83 ; \
    } \
    T along = 800.0*((x-0.797866)*(-0.471508)+(z-0.426598)*0.881862) ; \
    T across = 800.0*((x-0.797866)*(-0.37562)+(y-0.425939)*0.90475-(z-0.426598)*0.20084) ; \
    T gate = max(0.0,min(1.0,(x*0.797866+y*0.425939+z*0.426598-0.85)*20.0)) ; \
    T spine = abs(across-2.6*sin(along*0.09)) ; \
    T range_h = max(0.0,1.0-abs(along-58.0)/53.0-spine/17.0) ; \
    T peak_a = max(0.0,1.0-abs(along-55.0)/14.0-abs(across+2.7)/5.5) ; \
    T peak_b = max(0.0,1.0-abs(along-60.0)/15.0-abs(across-2.8)/6.0) ; \
    T fore = max(0.0,1.0-abs(along-11.0)/8.0-abs(across+4.4)/6.0) ; \
    T mid = max(0.0,1.0-abs(along-27.0)/15.0-abs(across-6.2)/8.0) ; \
    height_m = height_m + gate*(2400.0*range_h + 2050.0*max(peak_a,peak_b) + 620.0*fore + 1200.0*mid) ;
#define MOTOR_PLANET_TEXT_(...) #__VA_ARGS__
#define MOTOR_PLANET_TEXT(...) MOTOR_PLANET_TEXT_(__VA_ARGS__)
inline double ground_metres(double x,double y,double z){
    using std::sin; using std::floor; using std::min; using std::max; using std::abs;
    MOTOR_PLANET_FIELD(double,int)
    return max(0.0,height_m);
}
inline motor::string_t globe_shader(){
    return motor::string_t(R"(
    config global_planet {
        vertex_shader {
            in vec3_t pos : position ; out vec4_t pos : position ;
            out vec3_t direction : texcoord0 ; out vec3_t norm : texcoord1 ; out vec2_t data : texcoord2 ;
            vec4_t u_up ; vec4_t u_fwd ; vec4_t u_right ; vec4_t u_view ;
            void main() {
                vec3_t up = u_up.xyz ; vec3_t f = u_fwd.xyz ; vec3_t right = u_right.xyz ;
                vec3_t look = f*cos( u_fwd.w ) + up*sin( u_fwd.w ) ;
                vec3_t vertical = up*cos( u_fwd.w ) - f*sin( u_fwd.w ) ;
                out.direction = look + ( right*in.pos.x*u_view.x + vertical*in.pos.y )*0.5463 ;
                out.norm = up ; out.data = vec2_t( 0.0, 0.0 ) ;
                out.pos = vec4_t( in.pos.xy, 0.999999, 1.0 ) ;
                if( u_view.y > 0.5 ) {
                    float_t focus = 4.2 ;
                    float_t theta = 3.14159265 * pow( clamp( in.pos.y*0.5+0.5, 0.0, 1.0 ), focus ) ;
                    float_t phi = in.pos.x * 3.14159265 ;
                    vec3_t lateral = right*cos( phi ) + f*sin( phi ) ;
                    vec3_t p = normalize( up*cos( theta ) + lateral*sin( theta ) ) ;
                    vec3_t t = normalize( f*cos( phi ) - right*sin( phi ) ) ;
                    vec3_t v = up*sin( theta ) - lateral*cos( theta ) ;
                    float_t base = 0.0 ; float_t hx = 0.0 ; float_t hy = 0.0 ;
                    for( int_t i = 0 ; i < 3 ; i = i + 1 ) {
                        vec3_t q = p ;
                        if( i == 1 ) { q = normalize( p + t*0.000016 ) ; }
                        if( i == 2 ) { q = normalize( p + v*0.000016 ) ; }
                        float_t x = q.x ; float_t y = q.y ; float_t z = q.z ;
                        )") + MOTOR_PLANET_TEXT(MOTOR_PLANET_FIELD(float_t,int_t)) + R"(
                        if( i == 0 ) { base = height_m ; }
                        if( i == 1 ) { hx = height_m ; }
                        if( i == 2 ) { hy = height_m ; }
                    }
                    float_t land = max( 0.0, base ) ;
                    vec3_t world = p*( 800000.0 + land ) ;
                    vec3_t rel = world - up*( 800000.0 + u_up.w ) ;
                    float_t depth = dot( rel, look ) ;
                    float_t near_z = max( 0.7, u_up.w*0.0002 ) ;
                    float_t far_z = 4500000.0 ;
                    out.pos = vec4_t( dot( rel, right ) / ( 0.5463*u_view.x ), dot( rel, vertical ) / 0.5463, ( ( far_z+near_z )*depth - 2.0*far_z*near_z ) / ( far_z-near_z ), depth ) ;
                    out.direction = p ;
                    out.norm = normalize( p - t*( max( 0.0, hx ) - land )/12.8 - v*( max( 0.0, hy ) - land )/12.8 ) ;
                    out.data = vec2_t( base, length( rel ) ) ;
                }
            }
        }
        pixel_shader {
            in vec3_t direction : texcoord0 ; in vec3_t norm : texcoord1 ; in vec2_t data : texcoord2 ;
            out vec4_t color : color ; vec4_t u_up ; vec4_t u_view ; vec4_t u_weather ;
            tex2d_t rock_color ; tex2d_t rock_normal ; tex2d_t soil_color ; tex2d_t soil_normal ; tex2d_t gravel_color ; tex2d_t gravel_normal ;
            void main() {
                vec3_t p = normalize( in.direction ) ;
                vec3_t sun = normalize( vec3_t( cos( u_weather.x ), 0.57, sin( u_weather.x ) ) ) ;
                float_t space = smoothstep( 8000.0, 65000.0, u_up.w ) ;
                vec3_t air = vec3_t( 0.73, 1.05, 1.45 ) ;
                vec3_t col = vec3_t( 0.004, 0.008, 0.022 ) ;
                vec3_t eye = u_up.xyz * ( 800000.0 + u_up.w ) ;
                vec3_t ray = p ; float_t ray_end = 4000000.0 ;
                if( u_view.y < 0.5 ) {
                    float_t elevation = dot( ray, u_up.xyz ) ;
                    col = mix( mix( air, vec3_t( 0.15, 0.52, 1.12 ), smoothstep( 0.0, 0.65, elevation ) ), col, space ) ;
                    col += vec3_t( 4.0, 3.2, 1.9 ) * smoothstep( 0.9992, 0.9998, dot( ray, sun ) ) ;
                } else {
                    float_t h = in.data.x ; float_t dist = in.data.y ;
                    ray = normalize( p*(800000.0+max(0.0,h))-eye ) ; ray_end = dist ;
                    vec3_t n = normalize( in.norm ) ;
                    float_t local = 1.0 - smoothstep( 500.0, 2800.0, dist ) ;
                    float_t weave = 0.65*snoise_3d( p*125.0 ) + local*0.14*snoise_3d( p*590.0 ) ;
                    float_t slope = 1.0 - dot( p, n ) ;
                    vec3_t meadow = mix( vec3_t( 0.095, 0.25, 0.12 ), vec3_t( 0.42, 0.43, 0.17 ), smoothstep(-0.75,0.75,weave) ) ;
                    vec3_t rock = vec3_t( 0.44, 0.40, 0.35 ) * ( 0.9 + 0.22*weave ) ;
                    vec3_t soil = mix( meadow, rock, smoothstep(0.08,0.36,slope+0.05*weave) ) ;
                    float_t near_detail = 1.0-smoothstep(80.0,850.0,dist) ;
                    float_t grain = snoise_3d(p*1100.0)*near_detail ;
                    float_t bands = snoise_3d(p*940.0+vec3_t(13.7,4.2,19.1)) ;
                    float_t stone = smoothstep(0.06,0.31,slope+0.11*weave) ;
                    vec3_t scree = mix(vec3_t(0.26,0.23,0.21),vec3_t(0.62,0.58,0.51),0.5+0.5*bands*local) ;
                    soil = mix(soil,scree,stone*0.65) * (1.0+0.055*grain+0.09*local*weave) ;
                    if( h > -4.0 && dist < 16000.0 ){
                        vec3_t pos_m = p*(800000.0+max(0.0,h)) ;
                        vec3_t axis_w=n*n ; axis_w*=axis_w ;
                        axis_w=axis_w/(axis_w.x+axis_w.y+axis_w.z) ;
                        vec2_t warp=vec2_t(weave,weave*0.41)*0.07 ;
                        vec4_t u_fx=u_view ;
                        float_t micro=0.82*(1.0-smoothstep(190.0,950.0,dist)) ;
                        vec3_t photo_rock=vec3_t(1.0,1.0,1.0) ; vec3_t photo_soil=photo_rock ; vec3_t photo_gravel=photo_rock ;
                        vec3_t bump_rock=vec3_t(0.0,0.0,0.0) ; vec3_t bump_soil=bump_rock ; vec3_t bump_gravel=bump_rock ;
                        { vec3_t p=pos_m ;
                        )" + surface_layer(true,false) + surface_layer(false,false,false,true) + R"(
                        if(micro>0.01){
                        )" + surface_layer(true,true) + surface_layer(false,true,false,true) + R"(
                        }
                        if(h<18.0){
                        )" + surface_layer(false,false,true,true) + R"(
                        } }
                        float_t bank=1.0-smoothstep(2.0,18.0,h) ;
                        soil=mix(soil*mix(photo_soil,photo_rock,stone),vec3_t(0.40,0.35,0.29)*photo_gravel,bank) ;
                        vec3_t bump=mix(mix(bump_soil,bump_rock,stone),bump_gravel,bank) ;
                        n=normalize(n+(bump-n*dot(n,bump))*0.48) ;
                    }
                    float_t ice = smoothstep( 2300.0, 3050.0, h + 400.0*abs(p.y) + 85.0*weave - 1100.0*slope ) ;
                    soil = mix( soil, vec3_t( 0.89, 0.93, 1.0 ), ice ) ;
                    vec3_t ocean = mix( vec3_t( 0.018, 0.085, 0.18 ), vec3_t( 0.055, 0.43, 0.40 ), exp( min( 0.0,h ) / 33.0 ) ) ;
                    vec3_t albedo = mix( ocean, soil, smoothstep( -0.5, 2.5, h ) ) ;
                    col = albedo*( 0.20 + 3.2*max( dot( n, sun ), 0.0 ) ) ;
                    if( h < 0.0 ) {
                        col += vec3_t( 1.9, 1.6, 1.15 ) * pow( max( dot( reflect( -sun,n ), -ray ), 0.0 ), 90.0 ) ;
                    }
                    col = mix( col, air, (1.0-exp(-dist*0.000022))*(1.0-smoothstep(8000.0,24000.0,u_up.w))*0.62 ) ;
                    col += vec3_t( 0.12,0.45,0.88 )*space*pow(1.0-max(0.0,dot(p,-ray)),3.0) ;
                }
                // Intersect a world-fixed weather shell on either side of cloud altitude.
                float_t b = dot( eye, ray ) ;
                vec3_t off = eye - ray*b ;
                float_t disc = 803200.0*803200.0 - dot( off,off ) ;
                if( disc > 0.0 && u_weather.y > 0.0 ) {
                    float_t hit = -b-sqrt(disc) ;
                    if( hit <= 0.0 ) { hit = -b+sqrt(disc) ; }
                    if( hit > 0.0 && hit < ray_end ) {
                        vec3_t w = normalize(eye+ray*hit)*156.0 + vec3_t(u_weather.z*.013,0.0,0.0) ;
                        float_t cloud = snoise_3d(w) + 0.44*snoise_3d(w*2.9) + 0.16*snoise_3d(w*8.0) ;
                        float_t mask = smoothstep(0.95-u_weather.y,1.35-u_weather.y,cloud)*min(1.0,u_weather.y*3.0) ;
                        vec3_t cn = normalize(eye+ray*hit) ;
                        col = mix(col,vec3_t(0.89,0.94,1.0)*(0.27+2.7*max(0.0,dot(cn,sun))),mask*0.86) ;
                    }
                }
                out.color = vec4_t( col, 1.0 ) ;
            }
        }
    })";
}
#undef MOTOR_PLANET_TEXT
#undef MOTOR_PLANET_TEXT_
#undef MOTOR_PLANET_FIELD
}
