#pragma once
#include "capture_options.hpp"

#include <motor/platform/global.h>
#include <motor/graphics/frontend/gen4/frontend.hpp>
#include <motor/graphics/object/geometry_object.h>
#include <motor/graphics/object/msl_object.h>
#include <motor/graphics/object/state_object.h>
#include <motor/gfx/camera/generic_camera.h>
#include <motor/gfx/postprocess/hdr_postprocess_pipeline.h>
#include <motor/tool/imgui/imgui_property.h>
#include <motor/tool/imgui/imgui.h>
#include <motor/concurrent/global.h>
#include <motor/log/global.h>
#include <motor/memory/global.h>
#include <motor/profiling/global.h>
#include <motor/io/global.h>
#include <motor/std/string>

#include <chrono>
#include <cmath>
#include <algorithm>

#include "terrain_flight_msl.hpp"
#include "alpine_basin.hpp"
#include "terrain_materials.hpp"

namespace sample
{
    using namespace motor::core::types ;
    using v3 = motor::math::vec3f_t ;
    using v4 = motor::math::vec4f_t ;
    using mat = motor::math::mat4f_t ;
    using fe_t = motor::graphics::gen4::frontend_ptr_t ;
    struct options { bool d3d = false, smoke = false, shore = false, planet = false ; sample_support::capture_options capture ; } ;

    class flight_app : public motor::application::app
    {
        options _opts ;
        bool * _ok ;
        terrain_materials _materials ;
        alpine_basin _basin ;
        motor::graphics::geometry_object_t _quad, _grid ;
        motor::graphics::state_object_t _state ;
        motor::graphics::framebuffer_object_t _shadow_fb{"flight_shadow"} ;
        motor::graphics::state_object_t _shadow_state{"flight_shadow_state"} ;
        motor::graphics::msl_object_mtr_t _caster = nullptr ;
        motor::graphics::data_variable<mat> *_light_vp[3] = {} ;
        motor::gfx::hdr_postprocess_pipeline_mtr_t _hdr = nullptr ;
        motor::graphics::msl_object_mtr_t _shader[2] = {} ;
        struct bindings
        {
            motor::graphics::data_variable<v4> *eye, *sun ;
            motor::graphics::data_variable<mat> *matrix ;
        } _b[2] = {} ;
        motor::graphics::data_variable<v4> * _weather = nullptr ;
        bindings _reflection{} ;
        motor::graphics::data_variable<v4> * _fx[2] = {} ;
        motor::gfx::generic_camera_t _camera ;
        float _width = 1280, _height = 720, _x = 0, _z = 0, _alt = 47, _yaw = 0, _pitch = -0.09f ;
        float _speed = 43, _time = 0, _hour = 7.65f, _coverage = 0.74f, _route = 0.82f ;
        float _light_intensity = 1.0f ;
        bool _panel = false ;
        bool _approach = false ;
        float _progress = 0 ;
        float _forward = 0, _turn = 0, _lift = 0, _tilt = 0 ;
        bool _auto = true, _cycle = true, _quit = false ;
        unsigned _frames = 0 ;
        std::chrono::steady_clock::time_point _started ;

#ifdef _MSC_VER
#pragma warning( push )
#pragma warning( disable : 4723 )
#endif
        static motor::graphics::geometry_object_t make_grid( motor::string_t const & name, size_t const cells )
        {
            size_t const edge = cells + 1 ;
            auto vb = motor::graphics::vertex_buffer_t().add_layout_element(
                motor::graphics::vertex_attribute::position, motor::graphics::type::tfloat,
                motor::graphics::type_struct::vec3 ) ;
            vb.resize( edge * edge ).update<motor::math::vec3f_t>( [&]( auto * ptr, size_t )
            {
                for( size_t y = 0 ; y < edge ; ++y )
                    for( size_t x = 0 ; x < edge ; ++x )
                        ptr[y * edge + x] = motor::math::vec3f_t(
                            2.0f * float_t( x ) / float_t( cells ) - 1.0f,
                            2.0f * float_t( y ) / float_t( cells ) - 1.0f, 0.0f ) ;
            } ) ;
            auto ib = motor::graphics::index_buffer_t().set_layout_element( motor::graphics::type::tuint ) ;
            ib.resize( cells * cells * 6 ).update<uint_t>( [&]( auto * ptr, size_t )
            {
                size_t cursor = 0 ;
                for( size_t y = 0 ; y < cells ; ++y )
                    for( size_t x = 0 ; x < cells ; ++x )
                    {
                        uint_t const a = uint_t( y * edge + x ), b = a + uint_t( edge ) ;
                        ptr[cursor++] = a ; ptr[cursor++] = b ; ptr[cursor++] = a + 1 ;
                        ptr[cursor++] = a + 1 ; ptr[cursor++] = b ; ptr[cursor++] = b + 1 ;
                    }
            } ) ;
            return motor::graphics::geometry_object_t( name, motor::graphics::primitive_type::triangles,
                std::move( vb ), std::move( ib ) ) ;
        }
#ifdef _MSC_VER
#pragma warning( pop )
#endif


        void uniforms()
        {
            float const cp = std::cos(_pitch), a = (_hour - 6) * 0.26179939f ;
            v3 const eye(_x, _alt, _z), dir(std::sin(_yaw)*cp, std::sin(_pitch), -std::cos(_yaw)*cp) ;
            float const near_plane=_opts.planet ? std::max(1.2f,_alt*.0008f) : 1.2f ;
            _camera.make_perspective_fov(_width,_height,1.0f,near_plane,_opts.planet?120000.f:16000.f) ;
            _basin.select(_x,_alt,_z,_height) ;
            _camera.look_at(eye,v3(0,1,0),eye+dir) ;
            v4 const sunlight(-std::cos(a)*0.88f,std::sin(a),std::cos(a)*0.475f,_light_intensity) ;
            v3 const center(_x+dir.x()*220.f,_alt,_z+dir.z()*220.f) ;
            v3 const light(sunlight.x(),sunlight.y(),sunlight.z()) ;
            motor::gfx::generic_camera_t shadow ;
            shadow.make_orthographic(1100,1100,1.f,5000.f) ;
            shadow.look_at(center+light*2400.f,v3(.475f,0,.88f),center) ;
            for(auto *slot : _light_vp) slot->set(shadow.mat_proj()*shadow.mat_view()) ;
            for( auto & b : _b )
            {
                b.eye->set(v4(_x,_alt,_z,_width/_height)) ;
                b.sun->set(sunlight) ;
            }
            _weather->set(v4(_time,_coverage,_opts.planet?1.f:0.f,0)) ;
            _b[0].matrix->set(_camera.mat_cam()) ;
            _b[1].matrix->set(_camera.mat_proj()*_camera.mat_view()) ;
            _reflection.eye->set(v4(_x,_alt,_z,_width/_height)) ;
            _reflection.sun->set(sunlight) ;
            _reflection.matrix->set(_camera.mat_proj()*_camera.mat_view()) ;
            _fx[0]->set(v4(_time,_coverage,-1,1.0f/_height)) ;
            _fx[1]->set(v4(_time,_coverage,1,1.0f/_height)) ;
        }
        void descent_pose()
        {
            // Logarithmic altitude keeps the last kilometre of the approach flyable.
            follow_route();
            float const base=_alt, pitch=_pitch, t=1.f-_progress;
            float const f=t*t*(3.f-2.f*t);
            _alt=base*std::pow(32000.f/base,f);
            _pitch=pitch+(-1.51f-pitch)*std::clamp(std::log(_alt/base)/3.7f,0.f,1.f);
        }
        void inspect_shore()
        {
            _auto=false;
            auto const &a=_basin.shore();
            _x=a[0]+a[3]*1.8f; _z=a[2]+a[3]*3.6f;
            _alt=std::max(0.f,_basin.ground(_x,_z))+13.f;
            _yaw=std::atan2(a[0]-_x,_z-a[2])+.18f;
            _pitch=std::clamp(std::atan2(a[1]+a[3]*.7f-_alt,4.f*a[3])+.09f,-.6f,.12f);
        }
        void follow_route()
        {
            _x = 780*std::cos(_route) ; _z = 1280*std::sin(_route) ;
            float const tx=490*std::cos(_route-1.72f), tz=1060*std::sin(_route-1.72f) ;
            _yaw=std::atan2(tx-_x,_z-tz) ;
            _alt=std::max(0.f,_basin.ground(_x,_z))+96.f+48.f*std::sin(2*_route) ;
            _pitch=-0.055f+0.034f*std::sin(_route) ;
        }
    public:
        flight_app(options o, bool *ok) : _opts(o), _ok(ok) {}
        void_t on_init() noexcept override
        {
            _started = std::chrono::steady_clock::now() ;
            if(!_materials.load()){_quit=true;close();return;}
            _grid = _basin.build() ; _quad = make_grid("flight_quad",1) ;
            follow_route() ;
            if(_opts.planet){_approach=true; descent_pose();}
            if(_opts.shore){_approach=false; inspect_shore();}
            for( int i = 0 ; i < 2 ; ++i )
            {
                motor::graphics::msl_object_t sh(i ? "terrain_land" : "terrain_sky") ;
                sh.add(motor::graphics::msl_api_type::msl_4_0,i ? land_shader(_opts.planet) : sky_shader(_opts.planet)) ;
                sh.link_geometry(i ? "flight_grid" : "flight_quad") ;
                motor::graphics::variable_set_t vars ;
                _b[i].eye = vars.data_variable<v4>("u_eye") ;
                _b[i].sun = vars.data_variable<v4>("u_sun") ;
                _b[i].matrix = vars.data_variable<mat>(i ? "u_vp" : "u_camera") ;
                if(!i) _weather = vars.data_variable<v4>("u_weather") ;
                else {
                    motor::graphics::variable_set_t reflected ;
                    _light_vp[0]=vars.data_variable<mat>("u_light_vp") ;
                    _light_vp[1]=reflected.data_variable<mat>("u_light_vp") ;
                    vars.texture_variable("u_shadow")->set("flight_shadow.depth") ;
                    reflected.texture_variable("u_shadow")->set("flight_shadow.depth") ;
                    _materials.bind(vars); _materials.bind(reflected);
                    _reflection.eye=reflected.data_variable<v4>("u_eye") ;
                    _reflection.sun=reflected.data_variable<v4>("u_sun") ;
                    _reflection.matrix=reflected.data_variable<mat>("u_vp") ;
                    _fx[0]=reflected.data_variable<v4>("u_fx") ;
                    sh.add_variable_set(motor::shared(std::move(reflected))) ;
                    _fx[1]=vars.data_variable<v4>("u_fx") ;
                }
                sh.add_variable_set(motor::shared(std::move(vars))) ;
                _shader[i] = motor::shared(std::move(sh)) ;
            }
            motor::graphics::render_state_sets_t s ;
            _shadow_fb.set_target(motor::graphics::depth_stencil_target_type::depth32).resize(2048,2048) ;
            _caster=motor::shared(motor::graphics::msl_object_t("flight_caster")) ;
            _caster->add(motor::graphics::msl_api_type::msl_4_0, R"(
                config flight_caster {
                    vertex_shader {
                        in vec3_t p : position ; out vec4_t pos : position ; mat4_t u_light_vp ;
                        void main() { out.pos = u_light_vp * vec4_t( in.p, 1.0 ) ; }
                    }
                    pixel_shader { out vec4_t color : color ; void main() { out.color = vec4_t(1.0,1.0,1.0,1.0) ; } }
                })") ;
            _caster->link_geometry("flight_grid") ;
            motor::graphics::variable_set_t caster_vars ;
            _light_vp[2]=caster_vars.data_variable<mat>("u_light_vp") ;
            _caster->add_variable_set(motor::shared(std::move(caster_vars))) ;
            s.depth_s.do_change = s.depth_s.ss.do_activate = s.depth_s.ss.do_depth_write = true ;
            // This forward pass owns depth; there is no depth prepass.
            s.clear_s.do_change = s.clear_s.ss.do_activate = true ;
            s.clear_s.ss.do_color_clear = s.clear_s.ss.do_depth_clear = true ;
            s.polygon_s.do_change = true ; s.polygon_s.ss.do_activate = false ;
            s.blend_s.do_change = s.blend_s.ss.do_activate = true ;
            s.blend_s.ss.src_blend_factor = motor::graphics::blend_factor::src_alpha ;
            s.blend_s.ss.dst_blend_factor = motor::graphics::blend_factor::one_minus_src_alpha ;
            _state = motor::graphics::state_object_t("flight_state") ; _state.add_render_state_set(s) ;
            s.view_s.do_change=s.view_s.ss.do_activate=true ;
            s.view_s.ss.vp=motor::math::vec4ui_t(0,0,2048,2048) ;
            s.blend_s.ss.do_activate=false ;
            s.clear_s.ss.do_color_clear=false ;
            _shadow_state.add_render_state_set(s) ;
            motor::application::window_info_t info ;
            info.window_name = "motor | Alpine basin | F1: flight deck" ; info.w = 1280 ; info.h = 720 ;
            if(_opts.planet) info.window_name="motor | Planet approach | F1: flight deck";
            _opts.capture.apply(info) ; _width = float(info.w) ; _height = float(info.h) ;
            _hdr = motor::shared(motor::gfx::hdr_postprocess_pipeline_t(uint_t(info.w), uint_t(info.h))) ;
            _hdr->init() ;
            _hdr->on_resize_window(uint_t(info.w), uint_t(info.h)) ;
            info.gen = _opts.d3d ? motor::application::graphics_generation::gen4_d3d11 : motor::application::graphics_generation::gen4_gl4 ;
            uniforms() ;
            send_window_message(create_window(info),[](auto &w) {
                w.send_message(motor::application::show_message({true})) ;
                w.send_message(motor::application::vsync_message_t({true})) ;
            }) ;
        }
        void_t on_graphics(graphics_data_in_t d) noexcept override
        {
            float const dt = std::min(float(d.sec_dt),0.1f) ;
            _time += dt ;
            if(_cycle) _hour = std::fmod(_hour + dt*0.2f,24.0f) ;
            if(_approach) {
                _progress=std::min(1.f,_progress+dt/32.f); descent_pose();
                if(_progress>=1.f){_approach=false;_auto=true;}
            } else if(_auto) {
                _route=std::remainder(_route-dt*_speed/1030.f,6.2831853f) ;
                follow_route() ;
            } else {
            _yaw += dt * _turn ;
            _pitch = std::clamp(_pitch + dt*_tilt,_opts.planet?-1.55f:-0.85f,0.85f) ;
            float const flight_scale=_opts.planet?std::max(1.f,_alt/450.f):1.f;
            float const dist = _forward*_speed*dt*flight_scale ;
            _x=std::clamp(_x+std::sin(_yaw)*dist,-3880.f,3880.f) ;
            _z=std::clamp(_z-std::cos(_yaw)*dist,-3880.f,3880.f) ;
            _alt=std::clamp(_alt+dt*_lift*80.f*flight_scale,std::max(0.f,_basin.ground(_x,_z))+12.f,_opts.planet?38000.f:1510.f) ;
            }
            uniforms() ;
        }
        void_t on_first_frame(window_id_t const, fe_t fe, render_data_in_t) noexcept override
        {
            _materials.configure(fe);
            _hdr->init_render(fe) ;
            fe->configure<motor::graphics::framebuffer_object_t>(&_shadow_fb) ;
            fe->configure<motor::graphics::state_object_t>(&_shadow_state) ;
            fe->configure<motor::graphics::state_object_t>(&_state) ;
            fe->configure<motor::graphics::geometry_object_t>(&_grid) ;
            fe->configure<motor::graphics::msl_object_t>(_caster) ;
            fe->configure<motor::graphics::geometry_object_t>(&_quad) ;
            for(auto *s : _shader) fe->configure<motor::graphics::msl_object_t>(s) ;
        }
        void_t on_last_frame(window_id_t const, fe_t fe, render_data_in_t) noexcept override
        {
            for(auto *s : _shader) fe->release<motor::graphics::msl_object_t>(s) ;
            fe->release<motor::graphics::geometry_object_t>(&_grid) ;
            fe->release<motor::graphics::geometry_object_t>(&_quad) ;
            _materials.release(fe);
            _hdr->release_render(fe) ;
            fe->release<motor::graphics::msl_object_t>(_caster) ;
            fe->release<motor::graphics::state_object_t>(&_shadow_state) ;
            fe->release<motor::graphics::framebuffer_object_t>(&_shadow_fb) ;
            fe->release<motor::graphics::state_object_t>(&_state) ;
        }
        void_t on_render(window_id_t const, fe_t fe, render_data_in_t) noexcept override
        {
            if(_quit) return ;
            for(auto *s : _shader)
            {
                auto const st = fe->decode(s) ;
                if(st.first != motor::graphics::object_state::in_transit && st.second == motor::graphics::result::failed)
                { motor::log::global_t::error("Terrain flight shader failed") ; _quit=true ; close() ; return ; }
                if(st.first != motor::graphics::object_state::ready || st.second != motor::graphics::result::ok) return ;
            }
            using hdr_state = motor::gfx::postprocess_status_t::state_type ;
            auto const status = _hdr->check_status(fe) ;
            if(status.state == hdr_state::failed)
            { motor::log::global_t::error(motor::string_t("Terrain HDR stage failed: ") + status.stage) ; _quit=true ; close() ; return ; }
            if(status.state != hdr_state::ready) return ;
            auto const caster_status=fe->decode(_caster) ;
            if(caster_status.second==motor::graphics::result::failed)
            { motor::log::global_t::error("Terrain shadow shader failed"); _quit=true; close(); return; }
            if(caster_status.first!=motor::graphics::object_state::ready) return ;
            fe->use(&_shadow_fb) ; fe->push(&_shadow_state) ;
            _basin.each_draw([&](size_t start,size_t count){
                motor::graphics::gen4::backend_t::render_detail_t draw ;
                draw.start=start ; draw.num_elems=count ; fe->render(_caster,draw) ;
            }) ;
            fe->pop(motor::graphics::gen4::backend::pop_type::render_state) ;
            fe->unuse(motor::graphics::gen4::backend::unuse_type::framebuffer) ;
            fe->use(_hdr->borrow_hdr_fb(0)) ;
            fe->push(&_state) ;
            motor::graphics::gen4::backend_t::render_detail_t detail ;
            fe->render(_shader[0],detail) ;
            for(size_t pass=0;pass<2;++pass){
                detail.varset=pass;
                _basin.each_draw([&](size_t start,size_t count){
                    detail.start=start; detail.num_elems=count;
                    fe->render(_shader[1],detail);
                });
            }
            fe->pop(motor::graphics::gen4::backend::pop_type::render_state) ;
            fe->unuse(motor::graphics::gen4::backend::unuse_type::framebuffer) ;
            _hdr->render(fe,false) ;
            ++_frames ;
        }
        void_t on_frame_done() noexcept override
        {
            if(_opts.smoke && _frames >= 8 && !_quit) { *_ok=true ; _quit=true ; close() ; }
        }
        void_t on_update(update_data_in_t) noexcept override
        {
            if(_opts.smoke && !_quit && std::chrono::steady_clock::now()-_started > std::chrono::seconds(45))
            { _quit=true ; close() ; }
        }
        bool_t on_tool(window_id_t const, tool_data_ref_t) noexcept override
        {
            auto key = [](ImGuiKey k){ return ImGui::IsKeyDown(k) ? 1.0f : 0.0f ; } ;
            _forward=key(ImGuiKey_W)-key(ImGuiKey_S) ; _turn=key(ImGuiKey_D)-key(ImGuiKey_A) ;
            _lift=key(ImGuiKey_E)-key(ImGuiKey_Q) ; _tilt=key(ImGuiKey_UpArrow)-key(ImGuiKey_DownArrow) ;
            if(_forward || _turn || _lift || _tilt) {_auto=false;_approach=false;}
            if(ImGui::IsKeyPressed(ImGuiKey_F1,false)) _panel=!_panel ;
            if(ImGui::IsKeyPressed(ImGuiKey_F2,false)){_approach=false;inspect_shore();}
            if(!_panel) return false ;
            if(ImGui::Begin("Flight deck",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
            {
                if(_opts.planet){
                    if(ImGui::Button("Orbit: restart approach")){_progress=0;_approach=true;}
                    if(ImGui::SliderFloat("Approach",&_progress,0,1)){descent_pose();_approach=false;_auto=false;}
                    ImGui::Text("Altitude: %.0f m",_alt);
                }
                if(ImGui::Checkbox("Autopilot",&_auto)) _approach=false ;
                ImGui::SliderFloat("Speed",&_speed,4,160) ;
                auto const &lod=_basin.lod_counts();
                ImGui::Text("Terrain tiles L0 / L1 / L2 / L3: %u / %u / %u / %u",lod[0],lod[1],lod[2],lod[3]);
                ImGui::Checkbox("Day / night",&_cycle) ; ImGui::SliderFloat("Hour",&_hour,0,24) ;
                ImGui::SliderFloat("Light intensity",&_light_intensity,0.0f,4.0f,"%.2fx") ;
                ImGui::SliderFloat("Cloud cover",&_coverage,0,1.4f) ;
                if(ImGui::CollapsingHeader("HDR post-processing"))
                {
                    bool changed = false ;
                    for(auto const &p : _hdr->property_sheets())
                        changed |= motor::tool::imgui_property::handle(p.first,*p.second) ;
                    if(changed) _hdr->update_properies() ;
                }
            }
            ImGui::End() ; return true ;
        }
        void_t on_event(window_id_t const, motor::application::window_message_listener::state_vector_cref_t s) noexcept override
        {
            if(s.resize_changed && s.resize_msg.resize && s.resize_msg.w && s.resize_msg.h)
            {
                if(_width != float(s.resize_msg.w) || _height != float(s.resize_msg.h))
                {
                    _hdr->on_resize(uint_t(s.resize_msg.w),uint_t(s.resize_msg.h)) ;
                    _hdr->on_resize_window(uint_t(s.resize_msg.w),uint_t(s.resize_msg.h)) ;
                }
                _width=float(s.resize_msg.w) ; _height=float(s.resize_msg.h) ;
            }
            if(s.close_changed) { *_ok= !_opts.smoke && _frames>0 ; _quit=true ; close() ; }
        }
        void_t on_shutdown() noexcept override
        { for(auto &s : _shader) motor::release(motor::move(s)) ; motor::release(motor::move(_caster)) ; motor::release(motor::move(_hdr)) ; }
    } ;
}
inline int run_alpine_flight( int argc, char ** argv, bool planet )
{
    sample::options opts ;
    opts.planet=planet;
    for( int i = 1 ; i < argc ; ++i )
    {
        motor::string_t const arg( argv[i] ) ;
        if( arg == "--gl-only" ) opts.d3d = false ;
        else if( arg == "--d3d-only" ) opts.d3d = true ;
        else if( arg == "--smoke" ) opts.smoke = true ;
        else if( arg == "--shore" ) opts.shore = true ;
        else if( arg == "--youtube-short" && i + 1 < argc && opts.capture.parse( argv[i+1] ) ) ++i ;
        else
        {
            motor::log::global_t::status( motor::string_t("Usage: ")+(planet?"37_planet_orbit":"36_terrain_flight")+" [--gl-only|--d3d-only] [--shore] [--smoke] [--youtube-short square|vertical]" ) ;
            motor::log::global_t::deinit() ;
            return arg == "--help" ? 0 : 2 ;
        }
    }
#ifndef _WIN32
    if( opts.d3d )
    {
        motor::log::global_t::error( "D3D11 requires Windows." ) ;
        motor::log::global_t::deinit() ; return 2 ;
    }
#endif
    bool passed = false ;
    int result = 0 ;
    {
        auto carrier = motor::platform::global_t::create_carrier(
            motor::shared( sample::flight_app( opts, &passed ) ) ) ;
        result = carrier->exec() ;
        motor::release( motor::move( carrier ) ) ;
    }
    motor::concurrent::global::deinit() ;
    motor::log::global::deinit() ;
    motor::profiling::global::deinit() ;
    motor::io::global::deinit() ;
    auto const remaining = motor::memory::global::dump_to_std() ;
    return result != 0 ? result : ( remaining != 0 || !passed ? 1 : 0 ) ;
}
