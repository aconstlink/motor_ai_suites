#include "capture_options.hpp"

#include <motor/platform/global.h>
#include <motor/graphics/frontend/gen4/frontend.hpp>
#include <motor/graphics/object/geometry_object.h>
#include <motor/graphics/object/msl_object.h>
#include <motor/graphics/object/state_object.h>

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

#include "global_planet.hpp"
#include "planet_scatter.hpp"
#include "terrain_materials.hpp"

namespace sample
{
    using namespace motor::core::types ;
    using v4 = motor::math::vec4f_t ;
    using fe_t = motor::graphics::gen4::frontend_ptr_t ;
    struct options { bool d3d=false, smoke=false, surface=false, approach=false ; sample_support::capture_options capture ; } ;
    class planet_app : public motor::application::app
    {
        options _opts;
        bool *_ok;
        bool _quit=false, _panel=false, _cruise=true, _descend=true;
        unsigned _frames=0;
        float _width=1280, _height=720, _time=0, _clearance=1600000, _pitch=-1.52f, _cover=.55f, _sun=.78f;
        float _forward=0,_turn=0,_lift=0,_tilt=0,_speed=125;
        using v3=motor::math::vec3f_t;
        v3 _up=v3(.797866f,.425939f,.426598f).normalized(), _forward_dir=v3(-.471508f,0,.881862f);
        std::chrono::steady_clock::time_point _started;
        motor::graphics::geometry_object_t _quad;
        motor::graphics::state_object_t _state;
        motor::graphics::msl_object_mtr_t _shader=nullptr;
        motor::gfx::hdr_postprocess_pipeline_mtr_t _hdr=nullptr;
        struct slots { motor::graphics::data_variable<v4> *up,*fwd,*right,*view,*weather; } _slots[3]{};
        motor::graphics::geometry_object_t _scenery;
        motor::graphics::msl_object_mtr_t _scatter=nullptr;
        v3 _anchor=v3(0,0,0);
        size_t _scatter_count=0,_capacity=1;
        terrain_materials _materials;
        static constexpr size_t grid_cells=768;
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
            size_t index_count=6;
            for(size_t stride : {1u,2u,4u}) index_count+=6*cells*(cells/stride);
            ib.resize( index_count ).update<uint_t>( [&]( auto * ptr, size_t )
            {
                unsigned const last=unsigned(edge*edge-1), side=unsigned(cells);
                ptr[0]=0;ptr[1]=last-side;ptr[2]=side;ptr[3]=side;ptr[4]=last-side;ptr[5]=last;
                size_t cursor = 6 ;
                for(uint_t stride : {1u,2u,4u})
                for( size_t y = 0 ; y < cells ; y+=stride )
                    for( size_t x = 0 ; x < cells ; ++x )
                    {
                        uint_t const a = uint_t( y * edge + x ), b = a + uint_t( edge )*stride ;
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


        void uniforms(){
            auto const right=_forward_dir.crossed(_up).normalized();
            float const altitude=_clearance+float(ground_metres(_up.x(),_up.y(),_up.z()));
            for(int i=0;i<3;++i){
                auto &s=_slots[i];
                s.up->set(v4(_up.x(),_up.y(),_up.z(),altitude));
                s.fwd->set(v4(_forward_dir.x(),_forward_dir.y(),_forward_dir.z(),_pitch));
                s.right->set(v4(right.x(),right.y(),right.z(),0));
                s.view->set(v4(_width/_height,float(i),0,1.f/_height));
                s.weather->set(v4(_sun,_cover,_time,0));
            }
        }
    public:
        planet_app(options o,bool *ok):_opts(o),_ok(ok){}
        void_t on_init() noexcept override {
            _started=std::chrono::steady_clock::now();
            if(!_materials.load()){_quit=true;close();return;}
            _forward_dir=(_forward_dir-_up*_forward_dir.dot(_up)).normalized();
            if(_opts.surface){_descend=false;_clearance=80;_pitch=-.17f;}
            if(_opts.approach){_descend=false;_clearance=1050;_pitch=-.04f;_speed=215;}
            _quad=make_grid("globe_rings",grid_cells);
            motor::graphics::msl_object_t shader("global_planet");
            shader.add(motor::graphics::msl_api_type::msl_4_0,globe_shader());
            shader.link_geometry("globe_rings");
            auto vb=motor::graphics::vertex_buffer_t().add_layout_element(motor::graphics::vertex_attribute::position,motor::graphics::type::tfloat,motor::graphics::type_struct::vec3)
                .add_layout_element(motor::graphics::vertex_attribute::color0,motor::graphics::type::tfloat,motor::graphics::type_struct::vec3);
            vb.resize(1);
            _scenery=motor::graphics::geometry_object_t("planet_props",motor::graphics::primitive_type::triangles,std::move(vb));
            motor::graphics::msl_object_t props("planet_scatter");
            props.add(motor::graphics::msl_api_type::msl_4_0,scatter_shader());props.link_geometry("planet_props");
            for(auto &s:_slots){
                motor::graphics::variable_set_t vars;
                if(&s!=&_slots[2])_materials.bind(vars);
                s.up=vars.data_variable<v4>("u_up"); s.fwd=vars.data_variable<v4>("u_fwd");
                s.right=vars.data_variable<v4>("u_right"); s.view=vars.data_variable<v4>("u_view");
                s.weather=vars.data_variable<v4>("u_weather");
                (&s==&_slots[2]?props:shader).add_variable_set(motor::shared(std::move(vars)));
            }
            _shader=motor::shared(std::move(shader));
            _scatter=motor::shared(std::move(props));
            motor::graphics::render_state_sets_t s;
            s.depth_s.do_change=s.depth_s.ss.do_activate=s.depth_s.ss.do_depth_write=true;
            s.clear_s.ss.do_depth_clear=true;
            s.polygon_s.do_change=true; s.polygon_s.ss.do_activate=false;
            s.clear_s.do_change=s.clear_s.ss.do_activate=s.clear_s.ss.do_color_clear=true;
            _state=motor::graphics::state_object_t("planet_state"); _state.add_render_state_set(s);
            motor::application::window_info_t info ;
            info.window_name = "motor | Global planet flight | F1: controls" ; info.w = 1280 ; info.h = 720 ;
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
        void_t on_graphics(graphics_data_in_t d) noexcept override {
            float const dt=std::min(.1f,float(d.sec_dt)); _time+=dt;
            if(_descend){
                _clearance=std::max(165.f,_clearance*std::exp(-.19f*dt));
                _pitch=-.11f-1.41f*std::clamp(std::log(_clearance/165.f)/4.3f,0.f,1.f);
                if(_clearance<=165.f)_descend=false;
            }
            _clearance=std::clamp(_clearance+_lift*dt*std::max(80.f,_clearance*.65f),32.f,2200000.f);
            _pitch=std::clamp(_pitch+_tilt*dt,-1.56f,1.48f);
            auto const right=_forward_dir.crossed(_up);
            float const steer=_turn*dt;
            auto const f=(_forward_dir*std::cos(steer)+right*std::sin(steer)).normalized();
            float const altitude=_clearance+float(ground_metres(_up.x(),_up.y(),_up.z()));
            float const step=(_descend?0.f:(_cruise?1.f:_forward))*_speed*(1.f+_clearance/30000.f)*dt/(800000.f+altitude);
            auto const old_up=_up;
            _up=(old_up*std::cos(step)+f*std::sin(step)).normalized();
            auto transported=f*std::cos(step)-old_up*std::sin(step);
            _forward_dir=(transported-_up*transported.dot(_up)).normalized();
            uniforms();
        }
        void_t on_first_frame(window_id_t const,fe_t fe,render_data_in_t) noexcept override {
            _hdr->init_render(fe); fe->configure<motor::graphics::state_object_t>(&_state);
            _materials.configure(fe);
            fe->configure<motor::graphics::geometry_object_t>(&_quad); fe->configure<motor::graphics::msl_object_t>(_shader);
            fe->configure<motor::graphics::geometry_object_t>(&_scenery);fe->configure<motor::graphics::msl_object_t>(_scatter);
        }
        void_t on_last_frame(window_id_t const,fe_t fe,render_data_in_t) noexcept override {
            fe->release<motor::graphics::msl_object_t>(_shader); fe->release<motor::graphics::geometry_object_t>(&_quad);
            fe->release<motor::graphics::msl_object_t>(_scatter);fe->release<motor::graphics::geometry_object_t>(&_scenery);
            fe->release<motor::graphics::state_object_t>(&_state); _hdr->release_render(fe);
            _materials.release(fe);
        }
        void_t on_render(window_id_t const,fe_t fe,render_data_in_t) noexcept override {
            if(_quit)return;
            auto const st=fe->decode(_shader); auto const hdr=_hdr->check_status(fe);
            using state=motor::gfx::postprocess_status_t::state_type;
            auto const ps=fe->decode(_scatter);
            if(st.second==motor::graphics::result::failed || ps.second==motor::graphics::result::failed || hdr.state==state::failed){
                motor::log::global_t::error("Planet shader or HDR stage failed"); _quit=true; close(); return;
            }
            if(st.first!=motor::graphics::object_state::ready || ps.first!=motor::graphics::object_state::ready || hdr.state!=state::ready)return;
            if(_clearance<1200 && (_up-_anchor).length()*800000.f>180.f){
                auto vertices=scatter_near(_up);_anchor=_up;_scatter_count=vertices.size();
                if(_scatter_count){
                    bool grow=_capacity<_scatter_count;
                    if(grow){_capacity=_scatter_count+8192;_scenery.vertex_buffer().resize(_capacity);}
                    _scenery.vertex_buffer().update<scatter_vertex>(0,_scatter_count,[&](auto* dst,size_t){std::copy(vertices.begin(),vertices.end(),dst);});
                    if(grow)fe->configure<motor::graphics::geometry_object_t>(&_scenery);else fe->update(&_scenery);
                }
            }
            fe->use(_hdr->borrow_hdr_fb(0)); fe->push(&_state);
            motor::graphics::gen4::backend_t::render_detail_t draw; draw.num_elems=6; fe->render(_shader,draw);
            // Each band keeps every angular edge vertex. Changing radial stride
            // therefore never opens a crack against the next band.
            constexpr size_t band=32;
            constexpr double pi=3.141592653589793, R=800000.0;
            double const eye_r=R+_clearance+ground_metres(_up.x(),_up.y(),_up.z());
            double const horizon=std::acos(R/eye_r)+std::acos(R/(R+10000.));
            auto angle=[&](size_t row){return pi*std::pow(double(row)/grid_cells,4.2);};
            draw.varset=1;
            for(size_t row=0;row<grid_cells && angle(row)<horizon;row+=band){
                double a=angle(row+band/2);
                double range=std::hypot(double(_clearance),2.*R*std::sin(a*.5));
                double dr=R*(angle(row+band/2+1)-a);
                size_t stride=1, offset=6;
                // Bound projected interpolation error with an estimated terrain
                // curvature, rather than switching the entire globe at one altitude.
                for(size_t coarse : {2u,4u}){
                    double width=dr*coarse;
                    if(std::min(400.,0.0007*width*width)*_height/(1.0926*range)>2.0)break;
                    offset+=grid_cells*(grid_cells/stride)*6;
                    stride=coarse;
                }
                draw.start=offset+(row/stride)*grid_cells*6;
                draw.num_elems=(band/stride)*grid_cells*6;fe->render(_shader,draw);
            }
            if(_clearance<1200 && _scatter_count){draw.start=0;draw.num_elems=_scatter_count;draw.varset=0;fe->render(_scatter,draw);}
            fe->pop(motor::graphics::gen4::backend::pop_type::render_state);
            fe->unuse(motor::graphics::gen4::backend::unuse_type::framebuffer); _hdr->render(fe,false); ++_frames;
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
        bool_t on_tool(window_id_t const,tool_data_ref_t) noexcept override {
            auto key=[](ImGuiKey k){return ImGui::IsKeyDown(k)?1.f:0.f;};
            _forward=key(ImGuiKey_W)-key(ImGuiKey_S); _turn=key(ImGuiKey_D)-key(ImGuiKey_A);
            _tilt=key(ImGuiKey_UpArrow)-key(ImGuiKey_DownArrow); _lift=key(ImGuiKey_E)-key(ImGuiKey_Q);
            if(_forward || _lift || _tilt || _turn){_descend=false;_cruise=false;}
            if(ImGui::IsKeyPressed(ImGuiKey_F1,false))_panel=!_panel;
            if(!_panel)return false;
            if(ImGui::Begin("Planet flight")){
                ImGui::Checkbox("Cruise",&_cruise);
                ImGui::SliderFloat("Cruise speed",&_speed,40.f,1200.f,"%.0f m/s");
                if(ImGui::SliderFloat("Ground clearance",&_clearance,32.f,2200000.f,"%.0f m",ImGuiSliderFlags_Logarithmic))_descend=false;
                if(ImGui::Button("Return to orbit")){_clearance=1600000;_pitch=-1.52f;_descend=false;}
                ImGui::SameLine(); if(ImGui::Button("Descend")){_descend=true;_cruise=true;}
                ImGui::Text("Lat %.2f   Lon %.2f",std::asin(std::clamp(_up.y(),-1.f,1.f))*57.29578f,std::atan2(_up.z(),_up.x())*57.29578f);
                ImGui::SliderFloat("Cloud cover",&_cover,0,1);
                ImGui::SliderAngle("Sun angle",&_sun,-160,160);
            }
            ImGui::End(); return true;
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
        { motor::release(motor::move(_scatter)); motor::release(motor::move(_shader)) ; motor::release(motor::move(_hdr)) ; }
    } ;
}
int main( int argc, char ** argv )
{
    sample::options opts ;
    for( int i = 1 ; i < argc ; ++i )
    {
        motor::string_t const arg( argv[i] ) ;
        if( arg == "--gl-only" ) opts.d3d = false ;
        else if( arg == "--d3d-only" ) opts.d3d = true ;
        else if( arg == "--smoke" ) opts.smoke = true ;
        else if( arg == "--surface" ) opts.surface = true ;
        else if( arg == "--approach" ) opts.approach = true ;
        else if( arg == "--youtube-short" && i + 1 < argc && opts.capture.parse( argv[i+1] ) ) ++i ;
        else
        {
            motor::log::global_t::status( "Usage: 38_planet_flight [--gl-only|--d3d-only] [--surface|--approach] [--smoke] [--youtube-short square|vertical]" ) ;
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
            motor::shared( sample::planet_app( opts, &passed ) ) ) ;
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
