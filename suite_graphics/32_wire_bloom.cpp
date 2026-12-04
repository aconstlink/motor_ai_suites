#include "wire_bloom.hpp"
#include "capture_options.hpp"
#include <motor/platform/global.h>
#include <motor/tool/imgui/graph_view_wire.h>
#include <motor/gfx/primitive/tri_render_3d.h>
#include <motor/gfx/camera/generic_camera.h>
#include <motor/profiling/global.h>
#include <motor/io/global.h>
#include <motor/log/global.h>
#include <memory>
#include <cmath>

namespace wire_bloom
{
    using namespace motor::core::types;
    using v3=motor::math::vec3f_t;
    using v4=motor::math::vec4f_t;
    using frontend=motor::graphics::gen4::frontend_ptr_t;
    struct options { sample_support::capture_options capture; bool demo=false, d3d=false; };

    constexpr float tau=6.2831853f;
    float angle(unsigned i){ return tau*(.25f-float(i)/graph::voices); }

    // Each numbered blade folds on its own envelope and glows on its neighbour's flash.
    template<class Draw> void surface(graph::frame const& frame, Draw draw)
    {
        for(unsigned i=0;i<graph::voices;++i)
        {
            auto p=frame[i];
            auto section=[=](float u, float side){
                float s=std::sin(.5f*tau*u);
                float a=angle(i)+.12f*u;
                float r=.48f+3.35f*u*(1-.65f*p.lift);
                float w=side*(.035f+.48f*s);
                float z=.18f*s+2.65f*u*u*p.lift+(side==0 ? .20f*s : 0.f);
                return v3(r*std::cos(a)-w*std::sin(a),r*std::sin(a)+w*std::cos(a),z);
            };
            auto base=v3(.27f,.31f,.35f);
            auto fold=std::min(1.f,2.4f*p.lift), glow=std::min(1.f,2.4f*p.light);
            base=base*(1-fold)+v3(1.f,.40f,.09f)*fold;
            for(int k=0;k<14;++k)
            {
                float a=float(k)/14, b=float(k+1)/14;
                auto ridge=base*(.76f+.24f*a);
                if(a>=.5f) ridge=ridge*(1-glow)+v3(.12f,1.f,.83f)*glow;
                for(int side : {-1,1})
                {
                    auto c=v4(ridge*(side<0 ? .61f : 1.f),1);
                    auto l=section(a,float(side)), h=section(b,float(side));
                    auto m=section(a,0), n=section(b,0);
                    if(side<0){ draw(l,h,n,c); draw(l,n,m,c); }
                    else { draw(m,n,h,c); draw(m,h,l,c); }
                }
            }
        }
    }

    bool check()
    {
        graph g;
        if(!g.valid()) return false;
        motor::wire::inode::tier_builder::build_result topology{};
        motor::wire::inode::tier_builder::build(g.root(),topology);
        unsigned links=0;
        motor::wire::inode::tier_builder::output_slot_walk(topology,
            [&](auto *,auto const& next){ links += unsigned(next.size()); });
        if(topology.has_cylce || topology.num_nodes!=26 || links!=40) return false;
        // Eight single-voice patterns plus simultaneous hits; binary-exact time steps.
        for(unsigned j=0;j<32;++j) for(unsigned k=0;k<5;++k)
        {
            unsigned mask=j%4==3 ? 255u : 1u<<(j%8);
            auto const& f=g.step({float(j)+float(k)*.125f,j,k==0 ? mask : 0u,false});
            for(unsigned i=0;i<graph::voices;++i)
            {
                unsigned prev=(i+7)%8;
                float a=1.f-float(k)*.25f;
                float l=(mask&(1u<<i)) ? (.65f+.05f*i)*a*a : 0.f;
                float b=(mask&(1u<<prev)) && k<2 ? (.65f+.05f*prev)*(1.f-.5f*k) : 0.f;
                if(!(std::abs(f[i].lift-l)<.0001f && std::abs(f[i].light-b)<.0001f)) return false;
            }
        }
        auto f=g.step({33.f,0,0,true});
        if(f[0].lift<=0 || f[1].light<=0) return false;
        unsigned tris=0;
        surface(f,[&](auto,auto,auto,auto){ ++tris; });
        if(tris!=448) return false;
        for(unsigned j=0;j<16;++j)
        {
            auto const& walk=g.step({35.f+j,j+8,0,true,true});
            for(unsigned i=0;i<graph::voices;++i)
                if((walk[i].lift>0)!=(i==j%8) || (walk[i].light>0)!=(i==(j+1)%8)) return false;
        }
        return true;
    }

    class app : public motor::application::app
    {
        options _opt;
        std::unique_ptr<graph> _graph;
        motor::tool::imgui::canvas_2d_t _canvas;
        motor::tool::imgui::graph_viewer_t _view;
        motor::tool::imgui::graph_view_wire_t _wire_view;
        bool _fit_graph=true;
        motor::gfx::tri_render_3d_t _tris;
        motor::gfx::generic_camera_t _camera;
        motor::graphics::state_object_t _state{"wire.bloom.state"};
        size_t _w=1100,_h=800;
        unsigned _manual=0;
        float _time=0, _beats=0, _bpm=100;
        enum { walk, rhythm, manual };
        int _mode=walk;
        bool _dirty=true,_inspect=false,_has_frame=false;
    public:
        explicit app(options o):_opt(o){}
        app(app&& other) noexcept:app(other._opt){}
        void_t on_init(void_t) noexcept override
        {
            _graph=std::make_unique<graph>();
            if(!_graph->valid()){ motor::log::global_t::error("Wire bloom slot connection failed"); close(); return; }
            _wire_view.build(_view,_graph->root());
            _tris.init("wire.bloom.surface");
            motor::application::window_info_t w;
            w.w=1100; w.h=800; _opt.capture.apply(w); _w=w.w; _h=w.h;
            w.window_name="motor | Wire bloom";
            using gen=motor::application::graphics_generation;
            w.gen=_opt.d3d ? gen::gen4_d3d11 : gen::gen4_gl4;
            motor::graphics::render_state_sets_t s;
            s.view_s.do_change=s.view_s.ss.do_activate=true;
            s.clear_s.do_change=s.clear_s.ss.do_activate=true;
            s.clear_s.ss.do_color_clear=s.clear_s.ss.do_depth_clear=true;
            s.clear_s.ss.clear_color=v4(.024f,.030f,.042f,1);
            s.depth_s.do_change=s.depth_s.ss.do_activate=s.depth_s.ss.do_depth_write=true;
            s.polygon_s.do_change=true; s.polygon_s.ss.do_activate=false;
            _state.add_render_state_set(s);
            send_window_message(create_window(w),[](auto& wnd){
                wnd.send_message(motor::application::show_message({true}));
                wnd.send_message(motor::application::vsync_message_t({true}));
            });
        }
        void_t on_event(window_id_t,motor::application::window_message_listener::state_vector_cref_t e) noexcept override
        {
            if(e.resize_changed && e.resize_msg.resize && e.resize_msg.w && e.resize_msg.h)
            { _w=e.resize_msg.w; _h=e.resize_msg.h; _dirty=true; }
            if(e.close_changed) close();
        }
        void_t on_graphics(motor::application::app::graphics_data_in_t gd) noexcept override
        {
            if(!_graph || !_graph->valid()) return;
            float dt=gd.sec_dt*(_mode==rhythm ? 1.f : .4f);
            _time+=dt; _beats+=dt*_bpm/(_mode==rhythm ? 30.f : 60.f);
            auto const& f=_graph->step({_time,unsigned(_beats),_manual,_mode!=manual,_mode==walk}); _manual=0;
            float aspect=float(_w)/float(_h), dist=12.f/std::min(1.f,aspect);
            _camera.make_perspective_fov(float(_w),float(_h),.81f,.1f,120.f);
            _camera.look_at(v3(0,-.56f*dist,.86f*dist),v3(0,1,0),v3(0,0,.35f));
            _tris.set_view_proj(_camera.mat_view(),_camera.mat_proj());
            surface(f,[this](auto a,auto b,auto c,auto color){ _tris.draw(a,b,c,color); });
            _tris.prepare_for_rendering();
            _has_frame=true;
        }
        void_t on_first_frame(window_id_t,frontend fe,motor::application::app::render_data_in_t) noexcept override
        { _tris.configure(fe); }
        void_t on_render(window_id_t,frontend fe,motor::application::app::render_data_in_t) noexcept override
        {
            if(_dirty)
            {
                _state.access_render_state(0,[this](auto& s){s.view_s.ss.vp=motor::math::vec4ui_t(0,0,uint_t(_w),uint_t(_h)); return true;});
                fe->configure<motor::graphics::state_object_t>(&_state); _dirty=false;
            }
            _tris.prepare_for_rendering(fe); fe->push(&_state); _tris.render(fe);
            fe->pop(motor::graphics::gen4::backend::pop_type::render_state);
        }
        bool_t on_tool(window_id_t,motor::application::app::tool_data_ref_t) noexcept override
        {
            if(_opt.demo || !_graph) return false;
            if(_has_frame)
            {
                auto vp=_camera.mat_proj()*_camera.mat_view();
                auto display=ImGui::GetIO().DisplaySize;
                for(unsigned i=0;i<graph::voices;++i)
                {
                    float a=angle(i)+.12f;
                    auto p=vp*v4(4.08f*std::cos(a),4.08f*std::sin(a),0,1);
                    if(p.w()<=0) continue;
                    char label[]={char('1'+i),0};
                    auto size=ImGui::CalcTextSize(label);
                    ImVec2 at(.5f*(display.x*(1+p.x()/p.w())-size.x),.5f*(display.y*(1-p.y()/p.w())-size.y));
                    ImGui::GetBackgroundDrawList()->AddText(at,IM_COL32(225,230,232,255),label);
                }
            }
            if(ImGui::Begin("Transport",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::Combo("Pattern",&_mode,"Single step\0Rhythm\0Manual\0");
                ImGui::TextColored(ImVec4(1,.56f,.24f,1),"Fold"); ImGui::SameLine();
                ImGui::TextUnformatted("->"); ImGui::SameLine();
                ImGui::TextColored(ImVec4(.18f,1,.83f,1),"Neighbour flash");
                if(_mode==rhythm) ImGui::SliderFloat("Tempo",&_bpm,50,180,"%.0f BPM");
                for(unsigned i=0;i<graph::voices;++i)
                {
                    if(i) ImGui::SameLine();
                    if(ImGui::Button(motor::to_string(i+1).c_str())) { _mode=manual; _manual|=1u<<i; }
                }
                ImGui::Checkbox("Execution graph",&_inspect);
            }
            ImGui::End();
            if(_inspect)
            {
                auto display=ImGui::GetIO().DisplaySize;
                ImGui::SetNextWindowPos(ImVec2(8,display.y*.68f),ImGuiCond_FirstUseEver);
                ImGui::SetNextWindowSize(ImVec2(display.x*.78f,display.y*.30f),ImGuiCond_FirstUseEver);
                if(ImGui::Begin("Execution graph",&_inspect) && _canvas.begin("wire bloom",ImVec2()))
                {
                    if(_fit_graph)
                    {
                        auto const [lo,hi]=_view.calculate_extend();
                        _canvas.focus_via_rect(lo,hi); _fit_graph=false;
                    }
                    if(_view.begin(&_canvas)) { _wire_view.visualize(_view); _view.end(); }
                    _canvas.end();
                }
                ImGui::End();
            }
            return true;
        }
        void_t on_last_frame(window_id_t,frontend fe,motor::application::app::render_data_in_t) noexcept override
        { fe->release<motor::graphics::state_object_t>(&_state); }
        void_t on_shutdown(void_t) noexcept override { _tris.release(); _graph.reset(); }
    };
}

int main(int argc,char** argv)
{
    wire_bloom::options o; bool cpu=false;
    for(int i=1;i<argc;++i)
    {
        motor::string_t a(argv[i]);
        if(a=="--demo") o.demo=true;
        else if(a=="--cpu-only") cpu=true;
        else if(a=="--gl-only") o.d3d=false;
        else if(a=="--d3d-only") o.d3d=true;
        else if(a=="--youtube-short" && i+1<argc && o.capture.parse(argv[++i])) {}
        else
        {
            motor::log::global_t::status("32_wire_bloom [--demo] [--cpu-only] [--gl-only|--d3d-only] [--youtube-short square|vertical]");
            motor::log::global_t::deinit(); return a=="--help" ? 0 : 2;
        }
    }
    int code=0;
    if(cpu)
    {
        bool ok=wire_bloom::check(); motor::log::global_t::test("Scheduled wire bloom: topology, pulses and cross-voice joins",ok);
        code=ok ? 0 : 1;
    }
    else
    {
#ifndef _WIN32
        if(o.d3d) return 2;
#endif
        auto c=motor::platform::global_t::create_carrier(motor::shared(wire_bloom::app(o)));
        code=c->exec(); motor::release(motor::move(c));
    }
    motor::concurrent::global_t::deinit(); motor::profiling::global_t::deinit();
    motor::io::global_t::deinit(); motor::log::global_t::deinit();
    return code ? code : motor::memory::global_t::dump_to_std()!=0;
}
