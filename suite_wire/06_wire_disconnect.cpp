// Reproduce a changing satellite branch beside a permanent scene branch.
// Use the real task counters and queues, with all graph edits between completed frames.
#include <motor/wire/node/node.h>
#include <motor/memory/global.h>

// Older engine pins support disconnect but have no terminal sync node.
#if __has_include( <motor/wire/kit/update_sync_node.hpp> )
#include <motor/wire/kit/update_sync_node.hpp>
#define MOTOR_AI_UPDATE_SYNC
#if defined( MOTOR_AI_PLANET_LOOP )
#include "orbit.hpp"
#endif
#endif

#include <cstdio>

namespace
{
using namespace motor::core::types;
using node_t = motor::wire::funk_node_t;
using scheduler_t = motor::concurrent::task_t::scheduler_accessor;

// Drain synchronously so a missed join reports a failure instead of hanging.
void_t run_frame( node_t & start )
{
    motor::vector< motor::concurrent::task_mtr_t > queue;
    queue.push_back( start.get_task().move() );

    for( size_t i = 0; i < queue.size(); ++i )
    {
        auto * const task = queue[ i ];
        if( scheduler_t::will_execute( task ) && scheduler_t::execute( task ) )
        {
            scheduler_t::schedule( task, queue );
        }
        motor::memory::release_ptr( task );
    }
}

bool_t run( void_t )
{
    uint_t main_runs = 0, timer_runs = 0, satellite_runs = 0, end_runs = 0, sync_runs = 0;
    auto const make_node = []( motor::string_in_t name, uint_t & runs ) -> node_t *
    {
        return motor::shared( node_t( name, [ &runs ]( node_t * const ) { ++runs; } ) );
    };

    uint_t starts = 0;
    auto * start = make_node( "start", starts );
    auto * main_branch = make_node( "main", main_runs );
    auto * satellite = make_node( "satellite", satellite_runs );
    auto * end = make_node( "end", end_runs );
    auto * sync = make_node( "sync", sync_runs );
    node_t * timers[] = {
        make_node( "appear", timer_runs ),
        make_node( "rotate", timer_runs ),
        make_node( "disappear", timer_runs ),
    };

    start->then( motor::share( main_branch ) );
    main_branch->then( motor::share( end ) );
    end->then( motor::share( sync ) );
    for( auto * const timer : timers )
    {
        timer->then( motor::share( satellite ) );
    }

    auto const attach = [ & ]
    {
        for( auto * const timer : timers )
        {
            start->then( motor::share( timer ) );
        }
        satellite->then( motor::share( end ) );
    };
    auto const detach = [ & ]
    {
        for( auto * const timer : timers )
        {
            timer->disconnect( start );
        }
        satellite->disconnect( end );
    };

    auto const check_frame = [ & ]( char_cptr_t const stage, bool_t const attached )
    {
        main_runs = timer_runs = satellite_runs = end_runs = sync_runs = 0;
        run_frame( *start );

        if( main_runs == 1 && timer_runs == ( attached ? 3u : 0u ) &&
            satellite_runs == ( attached ? 1u : 0u ) && end_runs == 1 && sync_runs == 1 )
        {
            return true;
        }

        std::fprintf( stderr, "%s (frame %u): main=%u timers=%u satellite=%u end=%u sync=%u\n",
            stage, starts, main_runs, timer_runs, satellite_runs, end_runs, sync_runs );
        return false;
    };

    attach();
    bool_t ok = check_frame( "initial", true );
    // First isolate the missing decrement without touching the timer edges.
    satellite->disconnect( end );
    satellite->then( motor::share( end ) );
    ok = ok && check_frame( "reconnect join", true );

    for( uint_t i = 0; ok && i < 100; ++i )
    {
        detach();
        if( i % 2 == 0 )
        {
            detach();
            ok = check_frame( "detached", false );
        }
        attach();
        ok = ok && check_frame( "reattached", true );
    }

    if( ok )
    {
        end->disconnect();
        end->disconnect();
        main_branch->then( motor::share( end ) );
        satellite->then( motor::share( end ) );
        end->then( motor::share( sync ) );
        ok = check_frame( "rebuild join", true );
    }

#if defined( MOTOR_AI_UPDATE_SYNC )
    if( ok )
    {
        struct completion_probe : motor::wire::update_sync_node_t
        {
            using update_sync_node::update_sync_node;
            bool_t admitted_inside_callback = false;

            void_t execute( void_t ) noexcept override
            {
                update_sync_node::execute();
                admitted_inside_callback = this->try_begin();
            }
        };

        completion_probe * completion = motor::shared( completion_probe( "frame sync" ) );
        sync->then( motor::share( completion ) );

        // Reject a second update both while queued and inside the terminal callback.
        for( uint_t i = 0; ok && i < 100; ++i )
        {
            ok = completion->try_begin() && !completion->try_begin() &&
                 check_frame( "update sync", true ) && !completion->admitted_inside_callback;
        }
        if( !ok ) std::fprintf( stderr, "update sync failed at frame %u\n", starts );

#if defined( MOTOR_AI_PLANET_LOOP )
        // Request a rewind while the start task is running and retry after completion.
        using orbit_t = demos::planet::orbit_t;
        using machine_t = orbit_t::state_machine_t;
        orbit_t orbit;
        orbit.init_transitions();

        detach();
        uint_t rewires = 0;
        bool_t attached = false;
        auto const update = [ & ]( uint_t const ms )
        {
            if( !completion->try_begin() ) return false;

            orbit.tsm.update( ms, [ & ]( machine_t::state_funk_params const & params )
            {
                if( params.call_type == machine_t::call_state::abort )
                    return orbit_t::result::failed;
                if( params.call_type != machine_t::call_state::enter ) return orbit_t::result::ok;

                if( params.cur_state == orbit_t::state::hidden && attached )
                {
                    detach();
                    attached = false;
                    ++rewires;
                }
                else if( params.cur_state == orbit_t::state::appearing && !attached )
                {
                    attach();
                    attached = true;
                }
                return orbit_t::result::ok;
            } );
            return true;
        };

        bool_t early_update = false;
        start->set_funk( [ & ]( node_t * const )
        {
            ++starts;
            if( update( 5500 ) ) early_update = true;
        } );

        for( uint_t i = 0; ok && i < 100; ++i )
        {
            ok = update( 6500 ) && check_frame( "before rewind", true ) && !early_update &&
                 rewires == i && update( 5500 ) && check_frame( "after rewind", true ) &&
                 !early_update && rewires == i + 1 && !completion->admitted_inside_callback;
        }
        if( !ok )
        {
            std::fprintf( stderr,
                "planet loop: early_update=%d inside_callback=%d rewires=%u starts=%u\n",
                int_t( early_update ), int_t( completion->admitted_inside_callback ), rewires,
                starts );
        }
        start->set_funk( [ &starts ]( node_t * const ) { ++starts; } );
#endif
        motor::wire::release( motor::move( completion ) );
    }
#endif

    motor::wire::inode::disconnect_checked( start );
    motor::wire::inode::disconnect_checked( end );
    for( auto * timer : timers )
    {
        motor::wire::release( motor::move( timer ) );
    }
    for( auto * node : { start, main_branch, satellite, end, sync } )
    {
        motor::wire::release( motor::move( node ) );
    }
    return ok;
}
} // namespace

int main()
{
    using namespace motor::core::types;
    bool_t const ok = run();
    bool_t const clean = motor::memory::global_t::dump_to_std() == 0;
    return ok && clean ? 0 : 1;
}
