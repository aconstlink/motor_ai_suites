#include "frustum_obj_models.hpp"

#include <motor/platform/global.h>
#include <motor/graphics/object/state_object.h>
#include <motor/tool/imgui/imgui.h>
#include <motor/concurrent/global.h>
#include <motor/io/global.h>
#include <motor/log/global.h>
#include <motor/profiling/global.h>

#include <atomic>
#include <chrono>
#include <string_view>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace buddha
{
    using namespace motor::core::types ;
    using namespace intersection_sample ;
    namespace g = motor::graphics ;
    using fe_t = g::gen4::frontend_ptr_t ;
    using clock_t = std::chrono::steady_clock ;

    struct window_pair { int x, y, side, stride ; } ;

    static window_pair initial_layout()
    {
        RECT work {} ;
        if( !SystemParametersInfoW( SPI_GETWORKAREA, 0, &work, 0 ) )
            work = { 0, 0, GetSystemMetrics( SM_CXSCREEN ), GetSystemMetrics( SM_CYSCREEN ) } ;
        RECT frame {} ;
        AdjustWindowRectEx( &frame, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_APPWINDOW ) ;
        int const width = int( work.right - work.left ), height = int( work.bottom - work.top ) ;
        int const chrome_y = int( frame.bottom - frame.top ) ;
        // Motor positions the outer window. Only the painted border, not the
        // invisible resize margin inside that outer rectangle, separates the clients.
        int const border = MulDiv( GetSystemMetrics( SM_CXBORDER ), int( GetDpiForSystem() ), 96 ) ;
        int const side = std::max( 1, std::min( { 840, width / 2 - 2 * border, height - chrome_y } ) ) ;
        int const stride = side + 2 * border ;
        return { int( work.left ) + ( width - 2 * stride ) / 2 + int( frame.left ) + border,
            int( work.top ) + ( height - side - chrome_y ) / 2, side, stride } ;
    }

    constexpr char const * source = R"(
        config backend_buddha
        {
            vertex_shader
            {
                in vec3_t pos : position ; in vec3_t normal : normal ;
                out vec4_t pos : position ; out vec3_t nrm : texcoord0 ;
                mat4_t mvp ; mat4_t world ;
                void main()
                {
                    out.pos = mvp * vec4_t( in.pos, 1.0 ) ;
                    out.nrm = ( world * vec4_t( in.normal, 0.0 ) ).xyz ;
                }
            }
            pixel_shader
            {
                in vec3_t nrm : texcoord0 ; out vec4_t color : color ;
                vec4_t base_color ;
                void main()
                {
                    vec3_t n = normalize( in.nrm ) ;
                    float_t key = max( dot( n, normalize( vec3_t( -0.5, 0.8, 0.7 ) ) ), 0.0 ) ;
                    float_t fill = max( dot( n, normalize( vec3_t( 0.7, 0.3, -0.5 ) ) ), 0.0 ) ;
                    out.color = vec4_t( base_color.xyz * ( 0.25 + 0.70 * key + 0.20 * fill ), 1.0 ) ;
                }
            }
        }
    )" ;

    class app : public motor::application::app
    {
        struct view
        {
            window_id_t id = window_id_t( -1 ) ;
            uint_t width = 0, height = 0 ;
            bool dirty = true ;
            camera_t camera ;
            g::state_object_t state ;
            g::msl_object_mtr_t shader = nullptr ;
            g::data_variable<mat4_t> * mvp = nullptr, * world = nullptr ;
            g::data_variable<vec4_t> * color = nullptr ;
            std::atomic_uint completed { 0 } ;
        } ;

        view _views[2] ;
        obj_models::model & _model ;
        bool _smoke, & _passed ;
        float _color[3] = { .89f, .64f, .34f } ;
        float _yaw = 0 ;
        bool _spin = false ;
        clock_t::time_point _start ;

        view & get( window_id_t id ) { return _views[id == _views[0].id ? 0 : 1] ; }

    public:
        app( obj_models::model & model, bool smoke, bool & passed ) :
            _model( model ), _smoke( smoke ), _passed( passed ) {}
        app( app && other ) noexcept : app( other._model, other._smoke, other._passed ) {}

        void_t on_init( void_t ) noexcept override
        {
            _start = clock_t::now() ;
            auto const layout = initial_layout() ;
            for( size_t i = 0 ; i < 2 ; ++i )
            {
                auto & v = _views[i] ;
                v.width = v.height = uint_t( layout.side ) ;
                motor::string_t name = i == 0 ? "OpenGL 4" : "Direct3D 11" ;
                motor::string_t prefix = i == 0 ? "buddha.gl" : "buddha.d3d" ;
                v.shader = motor::shared( g::msl_object_t( prefix + ".shader", true ) ) ;
                v.shader->add( g::msl_api_type::msl_4_0, source ) ;
                v.shader->link_geometry( _model.geometry.name() ) ;
                auto vs = motor::shared( g::variable_set_t() ) ;
                v.mvp = vs->data_variable<mat4_t>( "mvp" ) ;
                v.world = vs->data_variable<mat4_t>( "world" ) ;
                v.color = vs->data_variable<vec4_t>( "base_color" ) ;
                v.shader->add_variable_set( motor::move( vs ) ) ;

                g::render_state_sets_t s ;
                s.clear_s.do_change = s.clear_s.ss.do_activate = true ;
                s.clear_s.ss.do_color_clear = s.clear_s.ss.do_depth_clear = true ;
                s.clear_s.ss.clear_color = vec4_t( .045f, .055f, .06f, 1 ) ;
                s.depth_s.do_change = s.depth_s.ss.do_activate = s.depth_s.ss.do_depth_write = true ;
                s.depth_s.ss.compare_funk = g::depth_compare::less_equal ;
                s.polygon_s.do_change = true ; s.polygon_s.ss.do_activate = false ;
                s.view_s.do_change = s.view_s.ss.do_activate = true ;
                s.view_s.ss.vp = motor::math::vec4ui_t( 0, 0, v.width, v.height ) ;
                v.state = g::state_object_t( prefix + ".state" ) ; v.state.add_render_state_set( s ) ;
                v.camera.look_at( vec3_t( 0, 2.1f, 6.8f ), vec3_t( 0, 1, 0 ), vec3_t( 0, 1.8f, 0 ) ) ;

                motor::application::window_info_t info ;
                info.window_name = "Happy Buddha | " + name ;
                info.x = layout.x + int( i ) * layout.stride ; info.y = layout.y ;
                info.w = v.width ; info.h = v.height ;
                info.gen = i == 0 ? motor::application::graphics_generation::gen4_gl4 :
                    motor::application::graphics_generation::gen4_d3d11 ;
                v.id = create_window( info ) ;
                send_window_message( v.id, []( auto & window )
                {
                    window.send_message( motor::application::show_message( { true } ) ) ;
                    window.send_message( motor::application::vsync_message_t( { true } ) ) ;
                } ) ;
            }
        }

        void_t on_graphics( graphics_data_in_t gd ) noexcept override
        {
            if( _spin ) _yaw = std::fmod( _yaw + 25.0f * gd.sec_dt, 360.0f ) ;
            mat4_t const world( motor::math::quat4f_t( _yaw * pi / 180.0f, vec3_t( 0, 1, 0 ) ).to_matrix(), 1.0f ) ;
            for( auto & v : _views )
            {
                v.camera.make_perspective_fov( float_t( v.width ), float_t( v.height ), .72f, .1f, 40.0f ) ;
                v.mvp->set( v.camera.mat_proj() * v.camera.mat_view() * world ) ;
                v.world->set( world ) ; v.color->set( vec4_t( _color[0], _color[1], _color[2], 1 ) ) ;
            }
        }

        void_t on_event( window_id_t id, motor::application::window_message_listener::state_vector_cref_t e ) noexcept override
        {
            if( e.close_changed ) close() ;
            if( e.resize_changed && e.resize_msg.resize && e.resize_msg.w > 0 && e.resize_msg.h > 0 )
            {
                auto & v = get( id ) ; v.width = uint_t( e.resize_msg.w ) ; v.height = uint_t( e.resize_msg.h ) ; v.dirty = true ;
            }
        }
        void_t on_first_frame( window_id_t id, fe_t fe, render_data_in_t ) noexcept override
        {
            fe->configure<g::geometry_object_t>( &_model.geometry ) ;
            fe->configure<g::msl_object_t>( get( id ).shader ) ;
        }
        void_t on_render( window_id_t id, fe_t fe, render_data_in_t ) noexcept override
        {
            auto & v = get( id ) ;
            if( v.dirty )
            {
                v.state.access_render_state( 0, [&]( auto & s )
                { s.view_s.ss.vp = motor::math::vec4ui_t( 0, 0, v.width, v.height ) ; return true ; } ) ;
                fe->configure<g::state_object_t>( &v.state ) ; v.dirty = false ;
            }
            fe->push( &v.state ) ;
            auto const status = fe->decode( v.shader ) ;
            if( status.first == g::object_state::ready && status.second == g::result::ok )
            {
                g::gen4::backend_t::render_detail_t detail ; detail.geo = detail.varset = 0 ;
                fe->render( v.shader, detail ) ;
                if( _smoke ) fe->fence( [&v]( auto phase )
                { if( phase == g::gen4::frontend::fence_phase::execute ) ++v.completed ; } ) ;
            }
            fe->pop( g::gen4::backend::pop_type::render_state ) ;
        }

        bool_t on_tool( window_id_t, tool_data_ref_t ) noexcept override
        {
            ImGui::SetNextWindowPos( ImVec2( 10, ImGui::GetIO().DisplaySize.y - 10 ), ImGuiCond_Always, ImVec2( 0, 1 ) ) ;
            if( ImGui::Begin( "Happy Buddha", nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
            {
                ImGui::SetNextItemWidth( 116 ) ;
                ImGui::ColorEdit3( "Base color", _color, ImGuiColorEditFlags_NoInputs ) ;
                ImGui::SameLine() ; ImGui::Checkbox( "Auto-rotate", &_spin ) ;
                ImGui::SetNextItemWidth( 140 ) ;
                ImGui::SliderFloat( "Rotation (Y)", &_yaw, 0, 360, "%.1f deg" ) ;
            }
            ImGui::End() ; return true ;
        }
        void_t on_update( update_data_in_t ) noexcept override
        {
            if( !_smoke ) return ;
            if( _views[0].completed >= 3 && _views[1].completed >= 3 )
            {
                _passed = true ; close() ;
            }
            else if( clock_t::now() - _start > std::chrono::seconds( 30 ) ) close() ;
        }
        void_t on_last_frame( window_id_t id, fe_t fe, render_data_in_t ) noexcept override
        {
            auto & v = get( id ) ;
            fe->release<g::msl_object_t>( v.shader ) ;
            fe->release<g::geometry_object_t>( &_model.geometry ) ;
            fe->release<g::state_object_t>( &v.state ) ;
        }
        void_t on_shutdown( void_t ) noexcept override
        {
            for( auto & v : _views ) motor::release( motor::move( v.shader ) ) ;
        }
    } ;

    int run( bool smoke )
    {
        obj_models::model model ;
        if( !load_happy_buddha( MOTOR_CULLING_OBJ_ASSETS, model ) ) return 1 ;
        bool passed = false ;
        auto carrier = motor::platform::global_t::create_carrier( motor::shared( app( model, smoke, passed ) ) ) ;
        int result = carrier->exec() ; motor::release( motor::move( carrier ) ) ;
        if( smoke ) motor::log::global_t::test( "[buddha] both backends executed draws", passed ) ;
        return result != 0 ? result : smoke && !passed ? 1 : 0 ;
    }
}

int main( int argc, char ** argv )
{
    bool const smoke = argc == 2 && std::string_view( argv[1] ) == "--smoke" ;
    if( argc > 1 && !smoke ) return 2 ;
    int const result = buddha::run( smoke ) ;
    motor::concurrent::global_t::deinit() ; motor::io::global_t::deinit() ;
    motor::profiling::global_t::deinit() ; motor::log::global_t::deinit() ;
    bool const clean = motor::memory::global_t::dump_to_std() == 0 ;
    return result != 0 ? result : clean ? 0 : 1 ;
}
