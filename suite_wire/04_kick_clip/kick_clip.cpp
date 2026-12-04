#include <motor/audio/util/onset_detector.hpp>
#include <motor/concurrent/global.h>
#include <motor/format/global.h>
#include <motor/format/future_items.hpp>
#include <motor/io/global.h>
#include <motor/log/global.h>
#include <motor/scene/component/trafo3d_component.h>
#include <motor/scene/node/group.h>
#include <motor/scene/visitor/variable_update_visitor.hpp>
#include <motor/wire/kit/trigger_filter_node.hpp>
#include <motor/wire/node/node_disconnector.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <semaphore>

namespace
{
    using filter = motor::wire::trigger_filter_node_t ;
    using scene = motor::format::scene_item_t ;

    motor::scene::node_ptr_t only_child( motor::scene::node_ptr_t n )
    {
        auto * group = dynamic_cast<motor::scene::group_ptr_t>( n ) ;
        return group && group->get_num_children() == 1 ? group->borrow_child( 0 ) : nullptr ;
    }

    bool run( scene & s )
    {
        auto * object = only_child( only_child( s.root ) ) ;
        auto * pose = object ? object->borrow_component<motor::scene::trafo3d_component_t>() : nullptr ;
        scene::animation_data * orbit = nullptr, * tilt = nullptr ;
        for( auto & a : s.animations )
        {
            if( a.name == "Orbit" ) orbit = &a ;
            if( a.name == "Tilt" ) tilt = &a ;
        }
        if( !pose || s.animations.size() != 2 || !orbit || !tilt ||
            !orbit->node || !orbit->weight || !tilt->node || !tilt->weight ||
            !s.start_node || !s.merger_node )
        {
            std::fprintf( stderr, "Fixture did not import the ring and its Orbit/Tilt clips\n" ) ;
            return false ;
        }
        auto * clip = tilt->node ;
        auto const [begin, end] = clip->get_time_range() ;
        if( begin != 0 || end != 500 || orbit->node->get_time_range() != scene::time_range_t{0,2000} ) return false ;
        orbit->weight->set_and_exchange( 1.f ) ;

        motor::audio::onset_detector detector ;
        filter * pulse = motor::shared( filter( "Kick playhead" ) ) ;
        filter::time_os_t * clock = motor::shared( filter::time_os_t( 0.0f ) ) ;
        bool ok = pulse->connect_time_is( motor::share( clock ) ) ;
        ok &= s.start_node->borrow_time_is()->connect( motor::share( clock ) ) ;
        auto const id = pulse->add_filter( []( auto const & d ){ return d.time_rel ; },
            { .duration = 0.5f, .tb = filter::trigger_behavoir::reset_on_trigger } ) ;
        ok &= pulse->reset_on_detrigger( id, true ) ;
        clip->connect_time_is( pulse->get_signal_os( id ).second ) ;
        pulse->then( motor::share( s.start_node ) ) ;

        std::binary_semaphore merged{ 0 } ;
        s.merger_node->set_funk( [&]( auto * ){ merged.release() ; } ) ;
        auto terminal = s.merger_node->get_task() ;
        constexpr float dt = 1.0f / 64.0f ;
        unsigned onsets = 0 ;
        for( int frame = 0; ok && frame <= 104; ++frame )
        {
            // Feed band power, not a canned trigger. The sustained first pulse must fire only once.
            float const level = (frame >= 8 && frame <= 11) || frame == 24 || frame == 64 ? 1.f : 0.f ;
            bool const onset = detector.update( level, dt ) ;
            float const weight = frame < 24 ? 0.f : frame < 64 ? .5f : 1.f ;
            tilt->weight->set_and_exchange( weight ) ;
            if( onset ) { ++onsets ; pulse->trigger() ; }
            clock->set_and_exchange( frame * dt ) ;
            motor::concurrent::global_t::schedule( pulse->get_task(), motor::concurrent::schedule_type::pool ) ;
            if( !merged.try_acquire_for( std::chrono::seconds( 5 ) ) )
            {
                std::fprintf( stderr, "Frame %d: timeout at imported merger\n", frame ) ;
                // A worker could still hold the semaphore or the scene.
                std::abort() ;
            }
            terminal->wait_until_executed() ;

            motor::scene::variable_update_visitor_t sync ;
            motor::scene::node_t::traverser( s.root ).apply( &sync ) ;
            auto const r = pose->get_trafo().get_rotation_matrix() ;
            // For Rz(orbit) * Rx(tilt), column zero isolates orbit, row two isolates tilt.
            float const degrees = std::atan2( r(2,1), r(2,2) ) * 57.2957795f ;
            float const orbit_deg = std::atan2( r(1,0), r(0,0) ) * 57.2957795f ;

            int const start = frame >= 64 ? 64 : frame >= 24 ? 24 : 8 ;
            int const age = frame - start ;
            bool const active = age >= 0 && age < 32 ;
            float const local_sec = active ? age * dt : 0.0f ;
            float const want_ms = 1000.0f * local_sec ;
            auto const ms = clip->borrow_time_ms_os()->get_value() ;
            // Exact at integral milliseconds. Between them allow sub-ms quantization only.
            bool const time_ok = std::abs( double(ms) - want_ms ) < 1.0 &&
                clip->borrow_time_sec_os()->get_value() == local_sec ;
            float const want_deg = weight * (ms <= 125 ? 30.0f * float(ms) / 125.0f :
                30.0f * (500.0f - float(ms)) / 375.0f) ;
            float const want_orbit = 45.0f * frame * dt ;
            bool const pose_ok = std::abs(degrees - want_deg) < 0.1f &&
                std::abs(orbit_deg - want_orbit) < 0.1f && std::abs(r(2,0)) < .001f ;
            ok = onset == (frame == 8 || frame == 24 || frame == 64) &&
                pulse->is_filter_active( id ) == active && time_ok && pose_ok ;
            if( !ok || onset || age == 8 || age == 32 )
                std::printf( "frame=%d onset=%d active=%d clip=%llu/%.3f ms tilt=%.3f/%.3f orbit=%.3f/%.3f deg%s\n",
                    frame, int(onset), int(pulse->is_filter_active(id)),
                    static_cast<unsigned long long>(ms), want_ms, degrees, want_deg, orbit_deg, want_orbit, ok ? "" : " FAIL" ) ;
        }

        s.merger_node->set_funk( []( auto * ){} ) ;
        motor::release( motor::move( terminal ) ) ;
        motor::wire::node_disconnector_t::disconnect_everyting( motor::share( pulse ) ) ;
        filter::time_os_t::release( motor::move( clock ) ) ;
        motor::release( motor::move( pulse ) ) ;
        if( ok ) std::printf( "105 frames; %u detected kicks\n", onsets ) ;
        return ok && onsets == 3 ;
    }
}

int main( int argc, char ** argv )
{
    if( argc != 2 ) return 2 ;
    motor::io::database_mtr_t db = motor::shared( motor::io::database_t( argv[1], "assets", "fixture" ) ) ;
    motor::format::module_registry_mtr_t reg = motor::format::global::register_default_modules(
        motor::shared( motor::format::module_registry_t() ) ) ;
    auto * item = reg->import_from( motor::io::location_t( "tilt.gltf" ), db ).get() ;
    auto * s = dynamic_cast<scene *>( item ) ;
    bool const ok = s && run( *s ) ;
    if( s ) for( auto & anim : s->animations )
    {
        motor::release( motor::move( anim.weight ) ) ;
        motor::release( motor::move( anim.node ) ) ;
    }
    if( item ) { item->release() ; motor::release( motor::move( item ) ) ; }
    motor::release( motor::move( reg ) ) ;
    motor::release( motor::move( db ) ) ;
    motor::io::global::deinit() ;
    motor::concurrent::global_t::deinit() ;
    motor::log::global_t::deinit() ;
    bool const clean = motor::memory::global_t::dump_to_std() == 0 ;
    return ok && clean ? 0 : 1 ;
}
