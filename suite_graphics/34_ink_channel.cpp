#include "capture_options.hpp"
#include "ink_channel_shaders.hpp"

#include <motor/platform/global.h>
#include <motor/graphics/frontend/gen4/frontend.hpp>
#include <motor/graphics/object/framebuffer_object.h>
#include <motor/graphics/object/msl_object.h>
#include <motor/tool/imgui/imgui.h>
#include <motor/concurrent/global.h>
#include <motor/io/global.h>
#include <motor/log/global.h>
#include <motor/profiling/global.h>
#include <algorithm>
#include <chrono>
#include <cstdio>

namespace ink
{
using namespace motor::core::types;
namespace g = motor::graphics;
using fe_t = g::gen4::frontend_ptr_t;
using v2 = motor::math::vec2f_t;
using v4 = motor::math::vec4f_t;
using clock_t = std::chrono::steady_clock;

struct options
{
    sample_support::capture_options capture;
    bool d3d = false, smoke = false;
};

class app : public motor::application::app
{
    enum target { mask, state, flow, divergence, p0, p1, target_count };
    enum program { geometry_mask, seed, zero, advection, div_field, jacobi, projection, display, program_count };
    static constexpr int resolution = 256;
    static constexpr int iterations = 18; // Even: final pressure is in p0.
    static_assert(iterations % 2 == 0);
    options opt;
    bool * passed;
    g::geometry_object_t quad;
    g::framebuffer_object_t fb[target_count];
    g::msl_object_mtr_t shader[program_count]{};
    g::state_object_t grid_state, window_state;
    g::data_variable<v4> *brush_var = nullptr, *view_var = nullptr;
    g::data_variable<float> *clock_var = nullptr;
    int width = 1120, height = 630;
    bool resized = true, initialized = false, drag = false, quitting = false;
    v2 mouse{0.0f}, impulse{0.0f};
    float elapsed = 0, accumulator = 0;
    unsigned ticks = 0;
    clock_t::time_point started;

    v4 view() const noexcept
    {
        bool const portrait = height > width;
        float const a = float(std::min(width,height)) / float(std::max(width,height));
        return v4(std::max(1.f, .5f/a), std::max(.5f, a), portrait ? 1.f : 0.f, 0.f);
    }
    void make_program(program id, char const * name, char const * uniforms, char const * body)
    {
        motor::string_t src = motor::string_t("config ") + name + R"(
        {
            vertex_shader {
                in vec2_t pos : position ; out vec4_t pos : position ; out vec2_t uv : texcoord0 ;
                void main() { out.pos = vec4_t( in.pos, 0.0, 1.0 ) ; out.uv = in.pos * 0.5 + 0.5 ; }
            }
            pixel_shader { in vec2_t uv : texcoord0 ; out vec4_t color : color ;
        )" + uniforms + R"(
                void main() {
                    float_t h = 0.00390625 ;
                    vec2_t dx = vec2_t( h, 0.0 ) ; vec2_t dy = vec2_t( 0.0, h ) ;
        )" + body + " } } }";
        shader[id] = motor::shared(g::msl_object_t(name));
        shader[id]->add(g::msl_api_type::msl_4_0, src).link_geometry(quad.name());
    }
    using binding = std::pair<char const *,target>;
    void bind(program id, std::initializer_list<binding> textures)
    {
        g::variable_set_t vars;
        for(auto const & b : textures) vars.texture_variable(b.first)->set(fb[b.second].name()+".0");
        if(id == advection)
        {
            brush_var = vars.data_variable<v4>("brush"); brush_var->set(v4(0.f));
            clock_var = vars.data_variable<float>("clock_s"); clock_var->set(0.f);
        }
        if(id == display) { view_var = vars.data_variable<v4>("view_rect"); view_var->set(view()); }
        shader[id]->add_variable_set(motor::shared(std::move(vars)));
    }
    void programs()
    {
        make_program(geometry_mask,"ink_mask_pass","",mask_pass); bind(geometry_mask,{});
        make_program(seed,"ink_seed","tex2d_t mask_tex ;",init_pass); bind(seed,{{"mask_tex",mask}});
        make_program(zero,"ink_zero","","out.color = vec4_t( 0.0, 0.0, 0.0, 0.0 ) ;"); bind(zero,{});
        make_program(advection,"ink_advect","tex2d_t mask_tex ; tex2d_t state_tex ; vec4_t brush ; float_t clock_s ;",advect_pass);
        bind(advection,{{"mask_tex",mask},{"state_tex",state}});
        make_program(div_field,"ink_divergence","tex2d_t mask_tex ; tex2d_t flow_tex ;",divergence_pass);
        bind(div_field,{{"mask_tex",mask},{"flow_tex",flow}});
        make_program(jacobi,"ink_jacobi","tex2d_t div_tex ; tex2d_t pressure_tex ;",pressure_pass);
        bind(jacobi,{{"div_tex",divergence},{"pressure_tex",p0}});
        bind(jacobi,{{"div_tex",divergence},{"pressure_tex",p1}});
        make_program(projection,"ink_project","tex2d_t div_tex ; tex2d_t flow_tex ; tex2d_t pressure_tex ;",project_pass);
        bind(projection,{{"div_tex",divergence},{"flow_tex",flow},{"pressure_tex",p0}});
        make_program(display,"ink_present","tex2d_t state_tex ; tex2d_t mask_tex ; vec4_t view_rect ;",present_pass);
        bind(display,{{"state_tex",state},{"mask_tex",mask}});
    }
    void pass(fe_t fe, program id, target dest, size_t vars = 0)
    {
        fe->use(&fb[dest]);
        fe->push(&grid_state);
        g::gen4::backend_t::render_detail_t detail; detail.varset = vars;
        fe->render(shader[id], detail);
        fe->pop(g::gen4::backend::pop_type::render_state);
        fe->unuse(g::gen4::backend::unuse_type::framebuffer);
    }
    template<class T> bool ready(fe_t fe, T * o)
    {
        auto const r = fe->decode(o);
        if(r.first == g::object_state::ready && r.second == g::result::ok) return true;
        if(r.first == g::object_state::in_transit || r.second != g::result::failed) return false;
        motor::log::global_t::error("Ink channel: configure failed for " + o->name());
        quitting = true; close(); return false;
    }
public:
    app(options o, bool *ok) : opt(o), passed(ok) {}
    void on_init() noexcept override
    {
        started = clock_t::now();
        motor::application::window_info_t w;
        w.w = width; w.h = height; opt.capture.apply(w); width=w.w; height=w.h;
        w.window_name = "motor | Ink Channel";
        using gen = motor::application::graphics_generation;
        w.gen = opt.d3d ? gen::gen4_d3d11 : gen::gen4_gl4;
        auto vb = g::vertex_buffer_t().add_layout_element(g::vertex_attribute::position,g::type::tfloat,g::type_struct::vec2);
        vb.resize(3).update<v2>([](v2 *p,size_t){ p[0]=v2(-1,-1); p[1]=v2(3,-1); p[2]=v2(-1,3); });
        auto ib = g::index_buffer_t().set_layout_element(g::type::tuint);
        ib.resize(3).update<uint_t>([](uint_t *p,size_t){ p[0]=0; p[1]=1; p[2]=2; });
        quad = g::geometry_object_t("ink_triangle",g::primitive_type::triangles,std::move(vb),std::move(ib));
        char const *names[]={"ink_mask","ink_state","ink_flow","ink_div","ink_p0","ink_p1"};
        for(int i=0;i<target_count;++i)
        {
            fb[i]=g::framebuffer_object_t(names[i]);
            fb[i].set_target(g::color_target_type::rgba_float_32).resize(resolution,resolution);
        }
        g::render_state_sets_t s;
        s.depth_s.do_change=true; s.depth_s.ss.do_activate=false; s.depth_s.ss.do_depth_write=false;
        s.polygon_s.do_change=true; s.polygon_s.ss.do_activate=false;
        s.clear_s.do_change=true; s.clear_s.ss.do_activate=false;
        s.view_s.do_change=s.view_s.ss.do_activate=true;
        grid_state=g::state_object_t("ink_grid"); window_state=g::state_object_t("ink_window");
        s.view_s.ss.vp=motor::math::vec4ui_t(0,0,resolution,resolution); grid_state.add_render_state_set(s);
        s.view_s.ss.vp=motor::math::vec4ui_t(0,0,uint_t(width),uint_t(height)); window_state.add_render_state_set(s);
        programs();
        send_window_message(create_window(w),[](auto & wnd){
            wnd.send_message(motor::application::show_message({true}));
            wnd.send_message(motor::application::cursor_message_t({true}));
            wnd.send_message(motor::application::vsync_message_t({true}));
        });
    }
    void on_event(window_id_t,motor::application::window_message_listener::state_vector_cref_t e) noexcept override
    {
        if(e.resize_changed && e.resize_msg.resize && e.resize_msg.w && e.resize_msg.h)
        { width=int(e.resize_msg.w); height=int(e.resize_msg.h); resized=true; drag=false; }
        if(e.close_changed) { quitting=true; close(); }
    }
    void on_first_frame(window_id_t,fe_t fe,render_data_in_t) noexcept override
    {
        fe->configure<g::geometry_object_t>(&quad);
        fe->configure<g::state_object_t>(&grid_state); fe->configure<g::state_object_t>(&window_state);
        for(auto & f:fb) fe->configure<g::framebuffer_object_t>(&f);
        for(auto * s:shader) fe->configure<g::msl_object_t>(s);
    }
    bool on_tool(window_id_t,tool_data_ref_t) noexcept override
    {
        auto const &io=ImGui::GetIO();
        if(!io.MouseDown[0] || !ImGui::IsMousePosValid() || io.DisplaySize.x<=0 || io.DisplaySize.y<=0)
        { drag=false; return false; }
        auto const v=view();
        float const x=io.MousePos.x/io.DisplaySize.x-.5f, y=.5f-io.MousePos.y/io.DisplaySize.y;
        v2 const next=v.z()>.5f ? v2(.5f+y*v.x(),.5f-x*v.y()) : v2(.5f+x*v.x(),.5f+y*v.y());
        if(drag) impulse += (next-mouse)*float(resolution);
        drag=true; mouse=next;
        return false;
    }
    void on_render(window_id_t,fe_t fe,render_data_in_t rd) noexcept override
    {
        if(quitting) return;
        if(resized)
        {
            window_state.access_render_state(0,[this](auto &s){ s.view_s.ss.vp=motor::math::vec4ui_t(0,0,uint_t(width),uint_t(height)); return true; });
            fe->configure<g::state_object_t>(&window_state); resized=false;
        }
        if(!initialized)
        {
            if(!ready(fe,&quad) || !ready(fe,&grid_state) || !ready(fe,&window_state)) return;
            for(auto & f:fb) if(!ready(fe,&f)) return;
            for(auto * s:shader) if(!ready(fe,s)) return;
            pass(fe,geometry_mask,mask); pass(fe,seed,state); pass(fe,zero,p0);
            initialized=true;
        }
        constexpr float dt=1.f/60.f;
        accumulator=std::min(2.f*dt,accumulator+rd.sec_dt);
        int const steps=int(accumulator/dt);
        if(steps)
        {
            elapsed+=dt*steps;
            clock_var->set(elapsed);
            auto limit=[steps](float x){return std::clamp(x/float(steps),-2.f,2.f);};
            brush_var->set(v4(mouse.x(),mouse.y(),limit(impulse.x()),limit(impulse.y())));
            impulse=v2(0.f);
        }
        for(int i=0;i<steps;++i)
        {
            pass(fe,advection,flow); pass(fe,div_field,divergence);
            for(int j=0;j<iterations;++j) pass(fe,jacobi,(j&1)?p0:p1,size_t(j&1));
            pass(fe,projection,state); accumulator-=dt; ++ticks;
        }
        view_var->set(view());
        fe->push(&window_state); fe->render(shader[display],g::gen4::backend_t::render_detail_t{});
        fe->pop(g::gen4::backend::pop_type::render_state);
        if(opt.smoke && ticks>=120){ *passed=true; quitting=true; close(); }
    }
    void on_update(update_data_in_t) noexcept override
    {
        if(opt.smoke && !quitting && clock_t::now()-started>std::chrono::seconds(60))
        { motor::log::global_t::error("Ink channel smoke timed out"); quitting=true; close(); }
    }
    void on_last_frame(window_id_t,fe_t fe,render_data_in_t) noexcept override
    {
        for(auto *s:shader) fe->release<g::msl_object_t>(s);
        for(auto &f:fb) fe->release<g::framebuffer_object_t>(&f);
        fe->release<g::state_object_t>(&window_state); fe->release<g::state_object_t>(&grid_state);
        fe->release<g::geometry_object_t>(&quad);
    }
    void on_shutdown() noexcept override { for(auto &s:shader) motor::release(motor::move(s)); }
};
}

int main(int argc,char **argv)
{
    ink::options o;
    for(int i=1;i<argc;++i)
    {
        motor::string_t const a(argv[i]);
        if(a=="--d3d-only") o.d3d=true;
        else if(a=="--gl-only") o.d3d=false;
        else if(a=="--smoke") o.smoke=true;
        else if(a=="--demo") {} // Continuous inlets are enabled in the interactive view too.
        else if(a=="--youtube-short" && i+1<argc && o.capture.parse(argv[++i])) {}
        else { std::puts("34_ink_channel [--gl-only|--d3d-only] [--smoke] [--demo] [--youtube-short square|vertical]"); return a=="--help"?0:2; }
    }
#ifndef _WIN32
    if(o.d3d) return 2;
#endif
    bool passed=false;
    auto carrier=motor::platform::global_t::create_carrier(motor::shared(ink::app(o,&passed)));
    int const rc=carrier->exec(); motor::release(motor::move(carrier));
    motor::concurrent::global_t::deinit(); motor::profiling::global_t::deinit();
    motor::io::global_t::deinit(); motor::log::global_t::deinit();
    auto const remaining=motor::memory::global::dump_to_std();
    return rc || remaining || (o.smoke && !passed) ? 1 : 0;
}
