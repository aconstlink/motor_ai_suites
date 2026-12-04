#pragma once

#include <motor/wire/kit/trigger_filter_node.hpp>
#include <motor/concurrent/global.h>
#include <array>
#include <semaphore>

namespace wire_bloom
{
    struct transport { float time{}; unsigned beat{}, manual{}; bool play{}, single_voice{}; };
    struct petal { float lift{}, light{}; };

    class graph
    {
        using node = motor::wire::funk_node_t;
        using filter = motor::wire::trigger_filter_node_t;
        using inode = motor::wire::inode;
        template<class T> using in = motor::wire::input_slot<T>;
        template<class T> using out = motor::wire::output_slot<T>;
    public:
        static constexpr unsigned voices = 8;
        using frame = std::array<petal, voices>;
    private:
        std::vector<inode*> _owned;
        node *_root{}, *_sink{};
        transport _input{};
        frame _frame{};
        std::array<in<petal>*, voices> _results{};
        std::binary_semaphore _done{0};
        bool _valid = true;

        template<class T> T* own(T* ptr) { _owned.push_back(ptr); return ptr; }
        node* make(motor::string_cref_t name)
        { return own<node>(motor::shared(node(name, [](node*){}))); }
        template<class T> static in<T>* input(node* n)
        {
            in<T>* s = motor::shared(in<T>(T{}));
            n->inputs().add(motor::share_unsafe(s)); return s;
        }
        template<class T> static out<T>* output(node* n)
        {
            out<T>* s = motor::shared(out<T>(T{}));
            n->outputs().add(motor::share_unsafe(s)); return s;
        }
        static void edge(inode* a, inode* b) { a->then(motor::share(b)); }
    public:
        graph()
        {
            _root = make("Transport"); _sink = make("Petal snapshot");
            auto* bus = output<transport>(_root);
            _root->set_funk([this,bus](node*){ bus->set_value(_input); });
            std::array<filter*,voices> filters{};
            std::array<size_t,voices> motion{}, flash{};
            for(unsigned i=0; i<voices; ++i)
            {
                auto suffix = " " + motor::to_string(i+1);
                auto* seq = make("Rhythm" + suffix);
                auto* f = filters[i] = own<filter>(motor::shared(filter()));
                f->set_name("Pulse" + suffix);
                auto* clock = output<float>(seq);
                auto* hit = output<unsigned>(seq);
                auto* amp = output<float>(seq);
                auto* t = input<transport>(seq);
                edge(_root,seq); edge(seq,f);
                _valid &= bus->connect(motor::share(t));
                seq->set_funk([=, last=~0u](node*) mutable {
                    auto const v=t->get_value();
                    bool accent=v.play && v.beat!=last && (v.single_voice ? v.beat%voices==i :
                        ((v.beat+i*3)%8==0 || (v.beat+2*i)%13==0));
                    last=v.beat;
                    clock->set_value(v.time); hit->set_value(accent || (v.manual & (1u<<i)) ? 1u : 0u);
                    amp->set_value(.65f+.05f*float(i));
                });
                _valid &= f->connect_time_is(motor::share(clock));
                _valid &= f->connect_trigger_is(motor::share(hit));
                motion[i]=f->add_filter([](auto const& d){
                    float r=1.f-d.time_rel/d.duration; return d.sig_start*r*r;
                });
                flash[i]=f->add_filter([](auto const& d){
                    return d.sig_start*(1.f-d.time_rel/d.duration);
                });
                for(auto id : {motion[i],flash[i]})
                {
                    _valid &= f->connect_signal_is(id,motor::share(amp));
                    _valid &= f->reset_on_detrigger(id,true);
                    _valid &= f->set_duration(id,id==motion[i] ? .5f : .25f);
                }
            }
            for(unsigned i=0; i<voices; ++i)
            {
                unsigned prev=(i+voices-1)%voices;
                auto* mix=make("Fold + rim " + motor::to_string(i+1));
                auto* lift=input<float>(mix); auto* rim=input<float>(mix);
                auto* shape=output<petal>(mix);
                edge(filters[i],mix); edge(filters[prev],mix); edge(mix,_sink);
                _valid &= filters[i]->connect_signal_os(motion[i],motor::share(lift));
                _valid &= filters[prev]->connect_signal_os(flash[prev],motor::share(rim));
                mix->set_funk([=](node*){ shape->set_value({lift->get_value(),rim->get_value()}); });
                _results[i]=input<petal>(_sink);
                _valid &= shape->connect(motor::share(_results[i]));
            }
            _sink->set_funk([this](node*){
                for(unsigned i=0;i<voices;++i) _frame[i]=_results[i]->get_value();
                _done.release();
            });
        }
        graph(graph const&)=delete;
        ~graph()
        {
            for(auto* n:_owned) n->disconnect();
            for(auto*& n:_owned) motor::release(motor::move(n));
        }
        bool valid() const { return _valid; }
        motor::wire::inode* root() const { return _root; }
        frame const& step(transport t)
        {
            _input=t;
            auto end=_sink->get_task();
            motor::concurrent::global_t::schedule(_root->get_task(),motor::concurrent::schedule_type::pool);
            _done.acquire();
            end->wait_until_executed();
            motor::release(motor::move(end));
            return _frame;
        }
    };
}
