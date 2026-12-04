#include <motor/platform/global.h>
#include <motor/tool/imgui/graph_viewer.h>
#include <motor/wire/node/node.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>

namespace
{
    using canvas = motor::tool::imgui::canvas_2d;
    using viewer = motor::tool::imgui::graph_viewer;
    using vec2 = motor::math::vec2f_t;
    using node = motor::wire::funk_node_t;
    using tiers = motor::wire::inode::tier_builder;

    struct graph_test
    {
        canvas can;
        viewer view;
        static constexpr int lanes = 4, voices = 4, processors = 5, columns = 9;
        static constexpr size_t count = 2 + lanes * (2 + voices * processors);
        static constexpr size_t edge_count = lanes * (2 + voices * (processors+1) + voices-1);
        static constexpr char const * lane_names[] = {"Orbit", "Surface", "Satellites", "Atmosphere"};
        static constexpr char const * stages[] = {"Clock", "Split", "Source", "Shape", "Modulate",
            "Filter", "Map", "Combine", "Output"};
        std::array<node*, count> nodes{};
        std::array<vec2, count> home{};
        std::array<size_t, count> ids{};
        bool registered = false;
        std::array<int, count> lane{}, col{};
        std::unordered_map<motor::wire::inode*, size_t> lookup;
        std::array<ImColor, lanes> const ink = {ImColor(99,202,191), ImColor(223,163,105),
            ImColor(184,160,224), ImColor(137,192,121)};
        vec2 const size{128, 32};
        tiers::build_result topology{};
        bool reverse = false;
        int focus = 0, step = 0;
        bool play = true;
        float time = 0;

        static float x(int c) { return -640.f + c * 146.f; }
        static float y(int l) { return 258.f - 172.f*l; }
        static ImColor mix(ImColor a, ImColor b, float t)
        {
            return ImColor(a.Value.x+(b.Value.x-a.Value.x)*t, a.Value.y+(b.Value.y-a.Value.y)*t,
                a.Value.z+(b.Value.z-a.Value.z)*t);
        }
        graph_test()
        {
            char const * sources[lanes][voices] = {
                {"Phase", "Tilt", "Radius", "Drift"}, {"Crust", "Ridges", "Basins", "Ice"},
                {"Relay", "Beacon", "Scout", "Debris"}, {"Haze", "Aurora", "Cloud", "Dust"}};
            char const * ops[processors-1][voices] = {
                {"Sine", "Ramp", "Triangle", "Noise"}, {"Rate", "Offset", "Gain", "Warp"},
                {"Smooth", "Limit", "Decay", "Damp"}, {"Rotate", "Scale", "Tint", "Blend"}};
            size_t used = 0;
            auto add = [&](char const * name, int c, int l, float center)
            {
                size_t i = used++;
                nodes[i] = motor::shared(node(name, [](node*){}));
                lookup.emplace(nodes[i], i);
                home[i] = vec2(x(c), center-size.y()*.5f);
                col[i] = c; lane[i] = l;
                return nodes[i];
            };
            auto connect = [](node * a, node * b){ a->then(motor::share(b)); };
            auto * clock = add("Transport",0,-1,0);
            auto * sink = add("Composite",8,-1,0);
            for( int l=0; l<lanes; ++l )
            {
                auto * split = add(lane_names[l],1,l,y(l));
                auto * sum = add("Mix",7,l,y(l));
                connect(clock,split); connect(sum,sink);
                node * last_mod = nullptr;
                for( int v=0; v<voices; ++v )
                {
                    auto * prev = split;
                    auto * mod = prev;
                    for( int p=0; p<processors; ++p )
                    {
                        auto * n = add(p ? ops[p-1][v] : sources[l][v],2+p,l,y(l)+60-40*v);
                        connect(prev,n);
                        if( p==2 ) mod=n;
                        if( p==3 && last_mod ) connect(last_mod,n);
                        prev=n;
                    }
                    connect(prev,sum);
                    last_mod=mod;
                }
            }
            tiers::build(clock, topology);
            reset();
        }
        graph_test(graph_test const&) = delete;
        ~graph_test()
        {
            for( auto * n : nodes ) n->disconnect();
            for( auto & n : nodes ) motor::release(motor::move(n));
        }
        void reset()
        {
            if( registered ) for( auto id : ids ) view.remove_node(id);
            for( size_t i=0; i<count; ++i ) register_node(i,home[i]);
            registered = true;
        }
        size_t index(motor::wire::inode * n) const
        {
            return lookup.at(n);
        }
        bool lit(int l) const { return !focus || l<0 || focus==l+1; }
        ImColor accent(int l) const { return l<0 ? ImColor(178,195,210) : ink[l]; }
        void register_node(size_t i, vec2 position)
        {
            ImColor const dark(22,26,31), tint=accent(lane[i]);
            ids[i] = view.add_node({nodes[i]->name(), position, size, mix(dark,tint,.40f),
                mix(dark,tint,.12f), ImColor(252,249,240), mix(dark,tint,.48f)});
        }
        bool draw(bool check)
        {
            if( !can.begin("wire", ImVec2(), { .draw_grid_coords=false, .grid_color = ImColor(36,42,46) }) ) return false;
            if( !view.begin(&can) ) { can.end(); return false; }
            auto * dl = ImGui::GetWindowDrawList();
            ImColor const dark(22,26,31);
            for( int l=0; l<lanes; ++l )
                can.draw_rect_filled({{x(1)-12,y(l)-81},{x(7)-x(1)+136,162},
                    mix(dark,ink[l],lit(l)?.09f:.025f),6});
            for( int c=2; c<=7; ++c )
                can.draw_text({stages[c],{x(c),350},14,ImColor(168,181,188)});
            // Draw nodes first to measure their headers, but keep links on the background channel.
            ImDrawListSplitter channels;
            channels.Split(dl,2);
            channels.SetCurrentChannel(dl,1);
            bool ok = true;
            for( size_t k = 0; k < nodes.size(); ++k )
            {
                auto i = reverse ? nodes.size()-1-k : k;
                ok &= view.draw_node(ids[i]);
            }
            channels.SetCurrentChannel(dl,0);
            size_t links = 0;
            tiers::output_slot_walk(topology, [&](auto * n, auto const & next)
            {
                auto a = index(n);
                for( auto * dest : next )
                {
                    auto b = index(dest);
                    int const first = dl->VtxBuffer.Size;
                    int l = lane[a]<0 ? lane[b] : lane[a];
                    view.draw_link({ids[a], ids[b], mix(dark,accent(l),
                        !lit(l) ? .16f : col[a]==step ? 1.f : .55f)});
                    ++links;
                    if( !check && play && lit(l) && col[a]==step )
                    {
                        // Highlight the actual stroke, so the trace also follows dragged nodes.
                        int const length = dl->VtxBuffer.Size-first;
                        int const peak = first + int(time/.65f*length);
                        for( int v=first; v<first+length; ++v )
                            if( std::abs(v-peak) <= std::max(2,length/12) )
                                dl->VtxBuffer[v].col |= IM_COL32(240,220,170,0);
                    }
                    if( !check ) continue;
                    // Check only vertices emitted by this link, against the two header pins.
                    auto near_pin = [&](vec2 p)
                    {
                        auto s = can.world_to_screen(p);
                        for( int v = first; v < dl->VtxBuffer.Size; ++v )
                        {
                            auto q = dl->VtxBuffer[v].pos;
                            if( std::abs(s.x-q.x)<4 && std::abs(s.y-q.y)<4 ) return true;
                        }
                        return false;
                    };
                    ok &= near_pin(home[a]+vec2(size.x(),size.y()-12))
                        && near_pin(home[b]+vec2(0,size.y()-12));
                }
            });
            channels.Merge(dl);
            view.end();
            can.end();
            return ok && topology.num_nodes == count && !topology.has_cylce && links == edge_count;
        }
    };

    int headless()
    {
        ImGui::CreateContext();
        auto & io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1400,830);
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        bool ok = true;
        {
            graph_test test;
            for( int frame = 0; frame < 2; ++frame )
            {
                if( frame )
                {
                    test.reverse = true; test.focus=3; test.step=4;
                    test.home[12] += vec2(42,33);
                    test.view.remove_node(test.ids[12]);
                    test.register_node(12,test.home[12]);
                }
                ImGui::NewFrame();
                ImGui::SetNextWindowPos(ImVec2(0,0));
                ImGui::SetNextWindowSize(io.DisplaySize);
                ImGui::Begin("graph test");
                ok &= test.draw(true);
                ImGui::End();
                ImGui::Render();
            }
        }
        ImGui::DestroyContext();
        std::printf("Graph viewer: %zu nodes, %zu links across two frames: %s\n",
            graph_test::count, graph_test::edge_count, ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }

    class app : public motor::application::app
    {
        std::unique_ptr<graph_test> test;
        void on_init() noexcept override
        {
            test = std::make_unique<graph_test>();
            motor::application::window_info_t wi;
            wi.w = 1400; wi.h = 830;
            wi.gen = motor::application::graphics_generation::gen4_auto;
            send_window_message(create_window(wi), [](window_view & w)
            {
                w.send_message(motor::application::show_message({true}));
                w.send_message(motor::application::cursor_message_t({true}));
                w.send_message(motor::application::vsync_message_t({true}));
            });
        }
        void on_event(window_id_t, motor::application::window_message_listener::state_vector_cref_t sv) noexcept override
        { if( sv.close_changed ) close(); }
        bool on_tool(window_id_t, motor::application::app::tool_data_ref_t) noexcept override
        {
            ImGui::SetNextWindowPos(ImVec2(0,0));
            ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
            if( ImGui::Begin("Orbital Patch | Wire graph", nullptr, ImGuiWindowFlags_NoCollapse |
                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove) )
            {
                if( test->play && (test->time += ImGui::GetIO().DeltaTime) >= .65f )
                { test->time=0; test->step=(test->step+1)%graph_test::columns; }
                ImGui::Text("%zu nodes   /   %zu links",graph_test::count,graph_test::edge_count);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(132);
                ImGui::Combo("##lane",&test->focus,"All sections\0Orbit\0Surface\0Satellites\0Atmosphere\0");
                ImGui::SameLine();
                ImGui::Checkbox("Trace",&test->play);
                ImGui::SameLine();
                if( ImGui::ArrowButton("Next stage",ImGuiDir_Right) )
                { test->play=false; test->step=(test->step+1)%graph_test::columns; }
                if( ImGui::IsItemHovered() ) ImGui::SetTooltip("Next stage");
                ImGui::SameLine();
                ImGui::Text("%02d  %s",test->step+1,graph_test::stages[test->step]);
                ImGui::SameLine(660);
                if( ImGui::Button("Reset layout") ) test->reset();
                ImGui::SameLine();
                ImGui::Checkbox("Reverse submission order", &test->reverse);
                test->draw(false);
            }
            ImGui::End();
            return true;
        }
        void on_shutdown() noexcept override { test.reset(); }
    };
}

int main(int argc, char ** argv)
{
    if( argc == 2 && std::strcmp(argv[1],"--cpu-only")==0 ) return headless();
    return motor::platform::global_t::create_and_exec<app>();
}
