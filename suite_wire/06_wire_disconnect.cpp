// Reproduce a changing satellite branch beside a permanent scene branch.
// Use the real task counters and queues, with all graph edits between completed frames.
#include <motor/wire/node/node.h>
#include <motor/memory/global.h>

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
