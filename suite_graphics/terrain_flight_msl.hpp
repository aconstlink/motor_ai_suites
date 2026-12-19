#pragma once

namespace sample
{
    // March only inside the bounds of isolated clusters, up to the visible surface.
    constexpr char const * mountain_clouds = R"(
        if( cover > 0.01 ) {
            float_t nearest = limit_t ;
            vec3_t cloud_rgb = radiance ;
            float_t opacity = 0.0 ;
            for( int_t c = 0 ; c < 7 ; ++c ) {
                float_t id = float_t( c ) ;
                float_t a = 0.44 + id * 0.898 ;
                vec3_t center = vec3_t( 1920.0 * cos( a ), 340.0 + 65.0 * sin( id * 2.3 ), 2050.0 * sin( a ) ) ;
                center.x += 90.0 * sin( 0.027 * clock_t + id ) ;
                center.z += 55.0 * sin( 0.018 * clock_t + id ) ;
                vec3_t oc = origin - center ;
                float_t along = -dot( oc, cr ) ;
                vec3_t off = oc + cr * along ;
                float_t discr = 395.0 * 395.0 - dot( off, off ) ;
                if( discr > 0.0 ) {
                    float_t half_t = sqrt( discr ) ;
                    float_t start_t = max( 0.0, along - half_t ) ;
                    float_t stop_t = min( nearest, along + half_t ) ;
                    if( stop_t > start_t ) {
                        float_t ds = ( stop_t - start_t ) / 28.0 ;
                        float_t trans = 1.0 ;
                        vec3_t sum = vec3_t( 0.0, 0.0, 0.0 ) ;
                        for( int_t j = 0 ; j < 28 ; ++j ) {
                            if( trans < 0.025 ) { break ; }
                            vec3_t q = oc + cr * ( start_t + ( float_t( j ) + 0.5 ) * ds ) ;
                            vec3_t v = ( q - vec3_t( -64.0, 0.0, 0.0 ) ) / vec3_t( 205.0, 82.0, 128.0 ) ;
                            vec3_t crown = ( q - vec3_t( 21.0, 54.0, 10.0 ) ) / vec3_t( 105.0, 118.0, 99.0 ) ;
                            vec3_t flank = ( q - vec3_t( 142.0, 5.0, -20.0 ) ) / vec3_t( 115.0, 78.0, 94.0 ) ;
                            if( dot( crown, crown ) < dot( v, v ) ) { v = crown ; }
                            if( dot( flank, flank ) < dot( v, v ) ) { v = flank ; }
                            float_t d = length( v ) ;
                            if( d < 1.28 && q.y > -80.0 ) {
                                vec3_t uv = q * 0.022 + vec3_t( id, 0.0, clock_t * 0.016 ) ;
                                float_t billow = snoise_3d( uv ) + 0.38 * snoise_3d( uv * 2.45 ) ;
                                float_t rho = smoothstep( 0.0, 0.30, 0.92 + 0.20 * cover - d + 0.27 * billow ) * smoothstep( -80.0, -53.0, q.y ) ;
                                float_t alpha_c = 1.0 - exp( -0.035 * cover * rho * ds ) ;
                                float_t lit = smoothstep( -0.48, 0.82, dot( v, u_sun.xyz ) + 0.28 * billow ) ;
                                vec3_t col = mix( vec3_t( 1.12, 1.36, 1.66 ), vec3_t( 4.7, 4.55, 4.25 ), lit ) ;
                                sum += trans * alpha_c * mix( col * 0.075, col, day ) ;
                                trans *= 1.0 - alpha_c ;
                            }
                        }
                        if( trans < 0.999 ) {
                            nearest = start_t ; cloud_rgb = sum ; opacity = 1.0 - trans ;
                        }
                    }
                }
            }
            if( opacity > 0.0 ) { radiance = radiance * ( 1.0 - opacity ) + cloud_rgb ; }
        }
    )";
    inline motor::string_t sky_shader(bool planet=false) { return motor::string_t(R"(
    config terrain_sky {
        vertex_shader {
            in vec3_t pos : position ;
            out vec4_t pos : position ;
            out vec3_t ray : texcoord0 ;
            mat4_t u_camera ;
            vec4_t u_eye ;
            void main() {
                out.pos = vec4_t( in.pos.xy, 0.99999, 1.0 ) ;
                vec4_t world_ray = u_camera * vec4_t( in.pos.x * u_eye.w * 0.5463, in.pos.y * 0.5463, -1.0, 0.0 ) ;
                out.ray = world_ray.xyz ;
            }
        }
        pixel_shader {
            in vec3_t ray : texcoord0 ;
            out vec4_t color : color ;
            vec4_t u_eye ;
            vec4_t u_sun ;
            vec4_t u_weather ;
            void main() {
                vec3_t rd = normalize( in.ray ) ;
                float_t day = smoothstep( -0.14, 0.28, u_sun.y ) ;
                vec3_t horizon = mix( vec3_t( 0.038, 0.058, 0.12 ), vec3_t( 0.68, 0.81, 0.87 ), day ) ;
                float_t dusk = exp( -7.0 * abs( u_sun.y ) ) ;
                horizon = mix( horizon, vec3_t( 0.98, 0.48, 0.27 ), dusk * 0.78 ) ;
                vec3_t zenith = mix( vec3_t( 0.008, 0.012, 0.047 ), vec3_t( 0.085, 0.34, 0.63 ), day ) ;
                vec3_t sky = mix( horizon, zenith, sqrt( clamp( rd.y, 0.0, 1.0 ) ) ) ;
                float_t shine = clamp( dot( rd, u_sun.xyz ), 0.0, 1.0 ) ;
                sky += vec3_t( 1.0, 0.72, 0.39 ) * ( 0.42 * pow( shine, 18.0 ) + 4.0 * smoothstep( 0.9994, 0.9998, shine ) ) ;
                sky += 2.4 * vec3_t( 0.72, 0.82, 1.0 ) * smoothstep( 0.9996, 0.99985, -dot( rd, u_sun.xyz ) ) ;
                float_t trans = 1.0 ;
                vec3_t light = vec3_t( 0.0, 0.0, 0.0 ) ;
                if( rd.y > 0.012 && u_weather.y > 0.0 ) {
                    float_t begin_t = ( 1580.0 - u_eye.y ) / rd.y ;
                    float_t end_t = min( 25000.0, ( 2030.0 - u_eye.y ) / rd.y ) ;
                    float_t step_t = max( 0.0, end_t - begin_t ) / 40.0 ;
                    float_t jitter = fract( sin( dot( rd.xy, vec2_t( 12.9898, 78.233 ) ) ) * 43758.54 ) ;
                    for( int_t i = 0 ; i < 40 ; ++i ) {
                        if( trans < 0.025 || step_t <= 0.0 ) { break ; }
                        vec3_t p = u_eye.xyz + rd * ( begin_t + ( float_t( i ) + 0.3 + 0.4 * jitter ) * step_t ) ;
                        float_t h = clamp( ( p.y - 1580.0 ) / 450.0, 0.0, 1.0 ) ;
                        vec3_t q = p * 0.0034 + vec3_t( u_weather.x * 0.009, 0.0, 0.0 ) ;
                        float_t shape = snoise_3d( q * 0.39 ) + 0.34 * snoise_3d( q ) + 0.12 * snoise_3d( q * 2.8 ) ;
                        float_t front = snoise_3d( q * 0.12 + vec3_t( 4.0, 1.0, 0.0 ) ) ;
                        float_t density = max( 0.0, shape + front * 0.38 + u_weather.y - 0.96 ) * 4.0 * h * ( 1.0 - h ) ;
                        float_t alpha = 1.0 - exp( -density * step_t * 0.021 ) ;
                        vec3_t shade = mix( vec3_t( 0.09, 0.13, 0.23 ), vec3_t( 0.65, 0.74, 0.84 ), day ) ;
                        float_t toward_light = snoise_3d( ( q + u_sun.xyz * 0.86 ) * 0.39 ) ;
                        float_t lit = clamp( 0.28 + h * 0.52 + ( shape - toward_light ) * 0.75, 0.0, 1.0 ) ;
                        shade = mix( shade, mix( vec3_t( 1.0, 0.63, 0.42 ), vec3_t( 1.0, 0.97, 0.90 ), day ), lit * max( day, dusk ) ) ;
                        light += trans * alpha * shade ;
                        trans *= 1.0 - alpha ;
                    }
                }
                vec3_t radiance = ( sky * trans + light ) * mix( 1.45, 5.4, day ) ;
                // World-anchored horizon rings: intersect from the moving eye so
                // nearer silhouettes shift against the distant range during flight.
                float_t planar = length( rd.xz ) ;
                if( planar > 0.60 && rd.y < 0.46 ) {
                    vec2_t heading = rd.xz / planar ;
                    float_t forward = dot( u_eye.xz, heading ) ;
                    for( int_t k = 0 ; k < 3 ; ++k ) {
                        float_t layer = float_t( k ) ;
                        float_t radius = 22000.0 - 6500.0 * layer ;
                        float_t reach = sqrt( forward * forward + radius * radius - dot( u_eye.xz, u_eye.xz ) ) - forward ;
                        vec2_t arc = ( u_eye.xz + heading * reach ) / radius ;
                        vec2_t uv = arc * ( 3.4 + 0.6 * layer ) + vec2_t( layer * 7.1, 21.3 ) ;
                        float_t broad = snoise_2d( uv ) ;
                        float_t teeth = abs( snoise_2d( uv * 3.8 ) ) ;
                        float_t ridge = radius * ( 0.205 - 0.030 * layer + 0.055 * broad - 0.014 * teeth + 0.003 * snoise_2d( uv * 12.0 ) ) ;
                        float_t below = ridge - ( u_eye.y + reach * rd.y / planar ) ;
                        float_t silhouette = smoothstep( -radius * 0.0007, radius * 0.0007, below ) ;
                        vec3_t range_color = mix( vec3_t( 0.47, 0.68, 0.93 ), vec3_t( 0.16, 0.31, 0.51 ), layer * 0.5 ) ;
                        range_color = mix( range_color, vec3_t( 0.48, 0.64, 0.80 ), 0.62 * smoothstep( 0.0, 0.11, below / radius ) ) ;
                        range_color *= 1.0 + 0.10 * broad - 0.06 * teeth ;
                        radiance = mix( radiance, range_color * mix( 0.14, 3.0, day ), silhouette ) ;
                    }
                }
                vec3_t origin = u_eye.xyz ; vec3_t cr = rd ; float_t limit_t = 12000.0 ;
                float_t cover = u_weather.y ; float_t clock_t = u_weather.x ;
                )") + mountain_clouds + R"(
                )" + motor::string_t(planet ? R"(
                float_t space = smoothstep( 650.0, 3400.0, u_eye.y ) ;
                if( space > 0.0 ) {
                    vec3_t eye_r = u_eye.xyz / 14000.0 + vec3_t( 0.0, 1.0, 0.0 ) ;
                    float_t b = dot( eye_r, rd ) ;
                    vec3_t offset = eye_r - rd * b ;
                    float_t d2 = dot( offset, offset ) ;
                    vec3_t orbital = vec3_t( 0.004, 0.007, 0.015 ) ;
                    if( b < 0.0 && d2 < 1.0 ) {
                        vec3_t n = normalize( offset - rd * sqrt( 1.0 - d2 ) ) ;
                        float_t h = snoise_3d( n * 2.45 ) + 0.50*snoise_3d( n*5.2 ) + 0.20*snoise_3d( n*13.0 ) ;
                        float_t region = smoothstep( 0.78, 0.97, n.y ) ;
                        h = mix( h, 0.30 + 0.18*snoise_3d( n*35.0 ), region ) ;
                        vec3_t ocean = mix( vec3_t( 0.022, 0.095, 0.22 ), vec3_t( 0.055, 0.37, 0.36 ), smoothstep( -0.3, 0.04, h ) ) ;
                        vec3_t land = mix( vec3_t( 0.19, 0.32, 0.13 ), vec3_t( 0.51, 0.41, 0.28 ), smoothstep( 0.17, 0.65, h ) ) ;
                        orbital = mix( ocean, land, smoothstep( 0.02, 0.05, h ) ) ;
                        float_t cloud = snoise_3d( n * 7.2 + vec3_t( clock_t*0.012, 1.5*n.x*n.x, 0.0 ) ) + 0.36*snoise_3d( n*24.0 ) ;
                        orbital = mix( orbital, vec3_t( 0.88, 0.91, 0.98 ), smoothstep( 0.85-cover, 1.24-cover, cloud ) * min( 1.0, cover*3.0 ) * (1.0-region) ) ;
                        orbital *= 0.14 + 3.4 * max( dot( n, u_sun.xyz ), 0.0 ) ;
                        orbital += vec3_t( 0.12, 0.47, 0.85 ) * pow( 1.0-max( dot( n, -rd ), 0.0 ), 3.0 ) ;
                    } else if( b < 0.0 ) {
                        orbital += vec3_t( 0.08, 0.31, 0.68 ) * exp( -70.0 * max( d2-1.0, 0.0 ) ) ;
                    }
                    radiance = mix( radiance, orbital, space ) ;
                }
                )" : "") + R"(
                out.color = vec4_t( radiance * u_sun.w, 1.0 ) ;
            }
        }
    })" ; }

    // Atlas levels start at x = 2*(1024-size). Select two filtered levels
    // from projected footprint and generate the same sampler code for both backends.
    inline motor::string_t surface_layer(bool rock, bool close_detail, bool gravel=false, bool spherical=false)
    {
        motor::string_t src="{\n";
        src+="float_t span = ";
        src+=gravel ? "2.4" : rock ? (close_detail?"2.8":"62.0") : (close_detail?"1.6":"18.0");
        src+=R"( ;
            float_t lod = clamp( log2( max( 1.0, dist * u_fx.w * 1160.0 / span ) ), 0.0, 9.0 ) ;
            float_t size0 = 1024.0 * exp2( -floor( lod ) ) ;
            float_t size1 = 0.5 * size0 ;
            vec3_t rgb = vec3_t( 0.0, 0.0, 0.0 ) ;
            vec3_t relief = vec3_t( 0.0, 0.0, 0.0 ) ;
        )";
        motor::string_t const base=gravel?"gravel":rock?"rock":"soil";
        for(int axis=0;axis<(rock||spherical?3:1);++axis){
            char const *uv=axis==0?"p.xz":axis==1?"p.zy":"p.xy";
            char const *weight=rock||spherical?(axis==0?"axis_w.y":axis==1?"axis_w.x":"axis_w.z"):"1.0";
            src+="{ vec2_t st = fract( "; src+=uv; src+=" / span + warp ) ;\n";
            src+=R"(vec2_t a = ( vec2_t( 2.0 * ( 1024.0 - size0 ) + 0.5, 0.5 ) + st * ( size0 - 1.0 ) ) / vec2_t( 2048.0, 1024.0 ) ;
                    vec2_t b = ( vec2_t( 2.0 * ( 1024.0 - size1 ) + 0.5, 0.5 ) + st * ( size1 - 1.0 ) ) / vec2_t( 2048.0, 1024.0 ) ;
                )";
            src+="rgb += "+motor::string_t(weight)+" * mix( texture( "+base+"_color, a ).xyz, texture( "+base+"_color, b ).xyz, fract( lod ) ) ;\n";
            src+="vec2_t tilt = mix( texture( "+base+"_normal, a ).xy, texture( "+base+"_normal, b ).xy, fract( lod ) ) * 2.0 - vec2_t( 1.0, 1.0 ) ;\n";
            char const *tangent=axis==0?"vec3_t( tilt.x, 0.0, tilt.y )":axis==1?"vec3_t( 0.0, tilt.y, tilt.x )":"vec3_t( tilt.x, tilt.y, 0.0 )";
            src+="relief += "+motor::string_t(weight)+" * "+tangent+" ; }\n";
        }
        if(!rock) src+="rgb = mix( vec3_t( 1.0, 1.0, 1.0 ) * dot( rgb, vec3_t( 0.26, 0.56, 0.18 ) ), rgb, 0.62 ) ;\n";
        if(close_detail || gravel) src+="rgb += ( rgb - vec3_t( 0.43, 0.43, 0.43 ) ) * 0.28 ;\n";
        motor::string_t strength=close_detail?"micro":"1.0";
        src+="photo_"+base+" *= mix( vec3_t( 1.0, 1.0, 1.0 ), clamp( rgb * ";
        src+=rock?"2.45":"2.35";
        src+=" , vec3_t( 0.28, 0.28, 0.28 ), vec3_t( 1.85, 1.85, 1.85 ) ), "+strength+" ) ;\n";
        src+="bump_"+base+" += relief * "+strength+" ; }\n";
        return src;
    }

    inline motor::string_t land_shader(bool planet=false) { return motor::string_t(R"(
    config terrain_land {
        vertex_shader {
            in vec3_t pos : position ;
            in vec3_t normal : normal ;
            in vec2_t material : texcoord0 ;
            out vec4_t pos : position ;
            out vec3_t surface : texcoord0 ;
            out vec3_t nrm : texcoord1 ;
            out vec2_t kind : texcoord2 ;
            mat4_t u_vp ;
            vec4_t u_fx ;
            void main() {
                out.surface = in.pos ;
                out.nrm = normalize( in.normal ) ;
                out.kind = in.material ;
                vec3_t p = in.pos ;
                if( u_fx.z < 0.0 ) {
                    p.y = -p.y ;
                    float_t ripple = sin( p.z * 0.21 + u_fx.x * 1.7 ) + 0.55 * sin( p.x * 0.34 - u_fx.x ) ;
                    p.x += ripple * min( 1.9, max( 0.0, -p.y * 0.018 ) ) ;
                } else { p.y = max( 0.0, p.y ) ; }
                )") + (planet ? R"(
                float_t radial = length( p.xz ) ;
                p.y *= 1.0 - smoothstep( 3750.0, 4750.0, radial ) ;
                p.y += ( sqrt( 196000000.0 - dot( p.xz, p.xz ) ) - 14000.0 ) * smoothstep( 1500.0, 4000.0, radial ) ;
                )" : "") + R"(
                out.pos = u_vp * vec4_t( p, 1.0 ) ;
            }
        }
        pixel_shader {
            in vec3_t surface : texcoord0 ;
            in vec3_t nrm : texcoord1 ;
            in vec2_t kind : texcoord2 ;
            out vec4_t color : color ;
            vec4_t u_eye ;
            tex2d_t rock_color ; tex2d_t rock_normal ;
            tex2d_t soil_color ; tex2d_t soil_normal ;
            tex2d_t gravel_color ; tex2d_t gravel_normal ;
            tex2d_t u_shadow ; mat4_t u_light_vp ;
            vec4_t u_sun ;
            vec4_t u_fx ;
            void main() {
                vec3_t p = in.surface ;
                vec3_t n = normalize( in.nrm ) ;
                vec3_t sun = u_sun.xyz ;
                float_t dist = length( p - u_eye.xyz ) ;
                float_t day = smoothstep( -0.16, 0.24, sun.y ) ;
                float_t dusk = exp( -4.0 * abs( sun.y ) ) ;
                vec3_t air = mix( vec3_t( 0.037, 0.06, 0.12 ), vec3_t( 0.60, 0.73, 0.81 ), day ) ;
                air = mix( air, vec3_t( 0.94, 0.58, 0.42 ), dusk * 0.64 ) ;
                float_t alpha = 1.0 ;
                vec3_t result = air ;
                vec4_t source = u_light_vp * vec4_t( p.x, max( 0.0, p.y ), p.z, 1.0 ) ;
                vec3_t coord = source.xyz / source.w * 0.5 + 0.5 ;
                float_t visibility = 1.0 ;
                float_t border = max( abs( coord.x - 0.5 ), abs( coord.y - 0.5 ) ) ;
                if( day > 0.0 && border < 0.499 && coord.z > 0.0 && coord.z < 1.0 ) {
                    float_t bias = 0.00012 + 0.00022 * ( 1.0 - max( dot( n, sun ), 0.0 ) ) ;
                    float_t filtered = 0.0 ;
                    { vec2_t uv = coord.xy + vec2_t( -1.0, -1.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    { vec2_t uv = coord.xy + vec2_t( 0.0, -1.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    { vec2_t uv = coord.xy + vec2_t( 1.0, -1.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    { vec2_t uv = coord.xy + vec2_t( -1.0, 0.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    { vec2_t uv = coord.xy + vec2_t( 0.0, 0.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    { vec2_t uv = coord.xy + vec2_t( 1.0, 0.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    { vec2_t uv = coord.xy + vec2_t( -1.0, 1.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    { vec2_t uv = coord.xy + vec2_t( 0.0, 1.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    { vec2_t uv = coord.xy + vec2_t( 1.0, 1.0 ) / 2048.0 ;
                      float_t depth = rt_texture( u_shadow, uv ).r ;
                      filtered += coord.z - bias <= depth ? 1.0 : 0.0 ; }
                    visibility = mix( filtered / 9.0, 1.0, smoothstep( 0.44, 0.499, border ) ) ;
                }
                float_t shore_height = p.y ;
                if( in.kind.x <= 0.0 && abs( p.y ) < 2.0 ) {
                    float_t inlet = snoise_2d( p.xz * 0.091 ) ;
                    float_t edge = snoise_2d( p.xz * 0.39 ) ;
                    float_t phase = p.x * 0.29 + p.z * 0.17 + 1.8 * inlet ;
                    float_t wash = 0.11 * sin( phase - u_fx.x * 1.65 ) + 0.045 * sin( phase * 1.57 + u_fx.x * 1.13 ) ;
                    shore_height -= ( 0.65 * inlet + 0.16 * edge + wash ) * ( 1.0 - smoothstep( 1.0, 2.0, abs( p.y ) ) ) ;
                }
                if( shore_height < 0.0 ) {
                    if( in.kind.x > 0.0 ) { discard ; }
                    if( u_fx.z < 0.0 ) { discard ; }
                    vec3_t view = normalize( u_eye.xyz - vec3_t( p.x, 0.0, p.z ) ) ;
                    vec2_t w = p.xz ;
                    float_t fetch = snoise_2d( w * 0.022 ) ;
                    float_t ripple = sin( w.x * 0.33 + w.y * 0.24 + 5.3 * fetch + u_fx.x * 1.7 ) ;
                    float_t chop = sin( w.y * 0.48 - w.x * 0.13 + 3.4 * fetch - u_fx.x * 1.4 ) ;
                    vec3_t wn = normalize( vec3_t( 0.028 * ripple, 1.0, 0.021 * chop ) ) ;
                    float_t fres = pow( 1.0 - clamp( dot( view, wn ), 0.0, 1.0 ), 3.0 ) ;
                    vec3_t water = mix( vec3_t( 0.025, 0.19, 0.22 ), vec3_t( 0.11, 0.49, 0.43 ), exp( p.y * 0.13 ) ) ;
                    if( p.y > -5.0 && dist < 240.0 ) {
                        vec2_t bed_uv = fract( p.xz / 2.4 + wn.xz * min( 1.0, -p.y ) ) ;
                        float_t lod = clamp( log2( max( 1.0, dist * u_fx.w * 1160.0 / 2.4 ) ), 0.0, 9.0 ) ;
                        float_t size0 = 1024.0 * exp2( -floor( lod ) ) ;
                        float_t size1 = size0 * 0.5 ;
                        vec2_t a = ( vec2_t( 2.0 * ( 1024.0 - size0 ) + 0.5, 0.5 ) + bed_uv * ( size0 - 1.0 ) ) / vec2_t( 2048.0, 1024.0 ) ;
                        vec2_t b = ( vec2_t( 2.0 * ( 1024.0 - size1 ) + 0.5, 0.5 ) + bed_uv * ( size1 - 1.0 ) ) / vec2_t( 2048.0, 1024.0 ) ;
                        vec3_t bed = mix( texture( gravel_color, a ).xyz, texture( gravel_color, b ).xyz, fract( lod ) ) ;
                        float_t transmission = exp( shore_height / max( 0.18, view.y ) ) * ( 1.0 - smoothstep( 150.0, 240.0, dist ) ) ;
                        water = mix( water, bed * vec3_t( 0.76, 0.77, 0.64 ), transmission ) ;
                    }
                    float_t glitter = ( 1.0 - smoothstep( 240.0, 1250.0, dist ) ) * pow( max( dot( reflect( -sun, wn ), view ), 0.0 ), 165.0 ) ;
                    result = water * ( 0.16 + 0.84 * day * mix( 0.55, 1.0, visibility ) ) + vec3_t( 1.0, 0.78, 0.46 ) * glitter * day * visibility ;
                    alpha = mix( 1.0, clamp( 0.89 - 0.74 * fres, 0.15, 0.95 ), smoothstep( 0.0, 0.19, -shore_height ) ) ;
                } else {
                    vec3_t bump_rock = vec3_t( 0.0, 0.0, 0.0 ) ;
                    vec3_t bump_gravel = vec3_t( 0.0, 0.0, 0.0 ) ;
                    vec3_t photo_gravel = vec3_t( 1.0, 1.0, 1.0 ) ;
                    vec3_t bump_soil = vec3_t( 0.0, 0.0, 0.0 ) ;
                    vec3_t photo_rock = vec3_t( 1.0, 1.0, 1.0 ) ;
                    vec3_t photo_soil = vec3_t( 1.0, 1.0, 1.0 ) ;
                    vec3_t axis_w = n * n ; axis_w *= axis_w ;
                    axis_w = axis_w / ( axis_w.x + axis_w.y + axis_w.z ) ;
                    vec2_t warp = vec2_t( snoise_3d( p * 0.0033 ), snoise_3d( p * 0.0047 ) ) * 0.29 ;
                    float_t micro = 0.84 * ( 1.0 - smoothstep( 190.0, 950.0, dist ) ) ;
                    if( in.kind.x <= 0.0 || in.kind.x > 2.5 ) {
                    )" + surface_layer(true,false) + surface_layer(false,false) + R"(
                        if( p.y < 28.0 && in.kind.x <= 0.0 ) {
                    )" + surface_layer(false,false,true) + R"(
                        }
                        if( micro > 0.0 ) {
                    )" + surface_layer(true,true) + surface_layer(false,true) + R"(
                        }
                    }
                    float_t coarse = snoise_3d( p * 0.086 ) ;
                    float_t grain = snoise_3d( p * 0.68 ) * ( 1.0 - smoothstep( 120.0, 660.0, dist ) ) ;
                    float_t slope = 1.0 - n.y ;
                    float_t strata = sin( p.y * 0.23 + p.x * 0.16 - p.z * 0.09 + coarse * 4.2 ) ;
                    float_t turf = 0.0 ;
                    if( in.kind.x <= 0.0 ) {
                        turf = snoise_2d( p.xz * 0.24 + warp ) + 0.45 * grain ;
                    }
                    vec3_t meadow = mix( vec3_t( 0.14, 0.30, 0.11 ), vec3_t( 0.34, 0.43, 0.17 ), smoothstep( -0.68, 0.62, coarse + turf * 0.45 ) ) ;
                    meadow = mix( meadow, vec3_t( 0.45, 0.43, 0.21 ), 0.66 * smoothstep( 0.32, 0.84, turf ) ) ;
                    vec3_t stone = vec3_t( 0.39, 0.37, 0.34 ) * ( 1.0 + 0.19 * coarse + 0.12 * strata + 0.12 * grain ) ;
                    meadow *= mix( vec3_t( 1.0, 1.0, 1.0 ) * dot( photo_soil, vec3_t( 0.26, 0.56, 0.18 ) ), photo_soil, 0.28 ) ;
                    stone *= photo_rock ;
                    // Coherent ledges cut across the slope; the grain only breaks
                    // their edges. Broadly crossfading two noisy colors loses both.
                    float_t fold = snoise_3d( p * 0.011 ) ;
                    float_t bed = sin( p.y * 0.091 + p.x * 0.037 - p.z * 0.022 + 1.8 * fold ) ;
                    float_t cut = slope + p.y * 0.00045 + 0.075 * fold + 0.041 * bed + 0.019 * coarse ;
                    float_t cliff = smoothstep( 0.15, 0.23, cut + 0.085 * turf + 0.032 * coarse ) ;
                    float_t seam = smoothstep( 0.69, 0.91, bed + 0.14 * coarse ) ;
                    stone *= 1.0 - 0.23 * seam ;
                    vec3_t albedo = mix( meadow, stone, cliff ) ;
                    float_t exposure = snoise_3d( p * 0.008 ) ;
                    float_t ledge = slope + 0.14 * exposure + 0.10 * coarse ;
                    float_t snowline = 263.0 + 125.0 * exposure + 63.0 * n.x ;
                    float_t snow = smoothstep( snowline, snowline + 96.0, p.y ) * ( 1.0 - smoothstep( 0.17, 0.43, ledge ) ) ;
                    stone *= 0.88 + 0.20 * exposure ;
                    albedo = mix( albedo, stone, smoothstep( 210.0, 335.0, p.y ) ) ;
                    albedo = mix( albedo, vec3_t( 0.89, 0.95, 1.0 ), snow ) ;
                    if( in.kind.x <= 0.0 || in.kind.x > 2.5 ) {
                        vec3_t delta = mix( bump_soil, bump_rock, max( cliff, smoothstep( 210.0, 335.0, p.y ) ) ) ;
                        if( in.kind.x > 2.5 ) { delta = bump_rock ; }
                        n = normalize( n + ( delta - n * dot( n, delta ) ) * ( 0.72 - snow * 0.55 ) ) ;
                    }
                    float_t gravel = snoise_3d( p * 0.29 + vec3_t( 0.0, 9.2, 0.0 ) ) ;
                    float_t bank = ( 1.0 - smoothstep( 0.65, 5.5, p.y + gravel * 1.6 + turf * 1.7 ) ) * ( 1.0 - cliff ) ;
                    vec3_t shingle = vec3_t( 0.46, 0.42, 0.34 ) * photo_gravel * ( 0.86 + 0.18 * gravel ) ;
                    shingle *= mix( 0.58, 1.0, smoothstep( 0.3, 2.8, p.y + 0.4 * gravel ) ) ;
                    albedo = mix( albedo, shingle, bank ) ;
                    if( in.kind.x <= 0.0 ) { n = normalize( mix( n, normalize( in.nrm + bump_gravel * 0.8 ), bank ) ) ; }
                    if( in.kind.x > 2.5 ) {
                        albedo = stone * in.kind.y ;
                        float_t near_rock = 1.0 - smoothstep( 45.0, 160.0, dist ) ;
                        if( near_rock > 0.0 ) {
                            vec3_t axis = vec3_t( 0.34, 1.0, -0.22 ) ;
                            float_t layers = dot( p, axis ) * 5.2 + 2.6 * snoise_3d( p * 0.75 ) ;
                            float_t band = sin( layers ) ;
                            float_t crack = 1.0 - smoothstep( 0.04, 0.34, abs( band ) ) ;
                            float_t mineral = smoothstep( 0.64, 0.96, band ) * smoothstep( -0.12, 0.48, snoise_3d( p * 1.3 ) ) ;
                            albedo *= 1.0 - 0.38 * crack * near_rock ;
                            albedo = mix( albedo, vec3_t( 0.63, 0.59, 0.50 ), mineral * near_rock * 0.44 ) ;
                            n = normalize( n + ( axis - n * dot( axis, n ) ) * cos( layers ) * crack * near_rock * 0.32 ) ;
                        }
                    } else if( in.kind.x > 1.5 ) { albedo = vec3_t( 0.26, 0.18, 0.115 ) ; }
                    else if( in.kind.x > 0.5 ) { albedo = mix( vec3_t( 0.065, 0.16, 0.12 ), vec3_t( 0.25, 0.37, 0.20 ), in.kind.y ) ; }
                    vec2_t shadow_p = p.xz + sun.xz * ( p.y - 1620.0 ) / max( 0.25, sun.y ) ;
                    float_t weather = snoise_3d( vec3_t( shadow_p.x * 0.00135 + u_fx.x * 0.009, 0.4, shadow_p.y * 0.00135 ) ) ;
                    float_t shade = 1.0 - 0.45 * smoothstep( 0.12, 0.62, weather + u_fx.y - 0.85 ) * smoothstep( 0.0, 0.3, u_fx.y ) ;
                    if( in.kind.x <= 0.0 ) {
                        float_t blocker = sun.x < 0.0 ? -in.kind.x : in.kind.y ;
                        float_t elev = sun.y / max( 0.08, length( sun.xz ) ) ;
                        shade *= mix( 0.12, 1.0, smoothstep( blocker - 0.035, blocker + 0.035, elev ) ) ;
                    }
                    vec3_t fill = mix( vec3_t( 0.065, 0.11, 0.21 ), vec3_t( 0.40, 0.48, 0.59 ), day ) ;
                    vec3_t key = mix( vec3_t( 1.21, 0.69, 0.40 ), vec3_t( 1.08, 1.01, 0.88 ), smoothstep( 0.0, 0.65, sun.y ) ) ;
                    vec3_t moon = vec3_t( 0.24, 0.32, 0.52 ) * ( 1.0 - day ) * max( dot( n, -sun ), 0.0 ) ;
                    result = albedo * ( fill + moon + 1.5 * key * day * shade * visibility * max( dot( n, sun ), 0.0 ) ) ;
                    float_t path = max( 0.0, dist - 200.0 ) ;
                    float_t valley = 1.0 - smoothstep( 100.0, 900.0, 0.5 * ( p.y + u_eye.y ) ) ;
                    float_t fog = 1.0 - exp( -path * ( 0.00012 + 0.00013 * valley ) ) ;
                    air = mix( air, vec3_t( 0.31, 0.49, 0.72 ), day * ( 1.0 - 0.75 * dusk ) ) ;
                    if( in.kind.x <= 0.0 ) { result *= mix( 0.78, 1.0, smoothstep( 0.0, 0.38, shore_height ) ) ; }
                    )" + (planet ? "fog *= 1.0 - 0.92 * smoothstep( 700.0, 7500.0, u_eye.y ) ;" : "") + R"(
                    result = mix( result, air, fog ) ;
                }
                vec3_t radiance = result * mix( 1.45, 3.9, day ) ;
                vec3_t origin = u_eye.xyz ;
                if( u_fx.z < 0.0 ) { origin.y = -origin.y ; }
                vec3_t delta_ray = vec3_t( p.x, max( 0.0, p.y ), p.z ) - origin ;
                float_t limit_t = min( length( delta_ray ), 12000.0 ) ;
                vec3_t cr = normalize( delta_ray ) ;
                float_t cover = u_fx.y ; float_t clock_t = u_fx.x ;
                )" + mountain_clouds + R"(
                )" + (planet ? R"(
                alpha *= 1.0 - smoothstep( 3820.0, 4750.0, length( p.xz ) ) * smoothstep( 700.0, 2600.0, u_eye.y ) ;
                )" : "") + R"(
                out.color = vec4_t( radiance * u_sun.w, alpha ) ;
            }
        }
    })"; }
}
