#include <motor/wire/node/node.h>
#include <motor/concurrent/global.h>
#include <motor/log/global.h>
#include <motor/memory/global.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <semaphore>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
    using node = motor::wire::funk_node_t ;
    using input = motor::wire::input_slot<float> ;
    using output = motor::wire::output_slot<float> ;
    using timer = std::chrono::steady_clock ;

    float phase( float t, unsigned track )
    {
        float const x = t + float( ( track * 37u ) % 256u ) / 256.0f ;
        return x >= 1.0f ? x - 1.0f : x ;
    }

    float pulse( float x ) { return 4.0f * x * ( 1.0f - x ) ; }
    float scale( float x ) { return 1.0f + 0.25f * x ; }

    // Vary the arithmetic, not the topology. Every partial contributes to the next stage.
    float add_harmonics( float x, unsigned partials )
    {
        double const angle = 0.5 + 2.0 * double( x ) ;
        double sum = 0.0 ;
        for( unsigned k = 1; k <= partials; ++k )
            sum += std::sin( angle * k ) / k ;
        return float( x + 0.01 * sum ) ;
    }

    node * make_node( char const * name )
    {
        return motor::shared( node( name, []( node * ) {} ) ) ;
    }

    output * add_output( node * n )
    {
        output * s = motor::shared( output( 0.0f ) ) ;
        n->outputs().add( motor::share_unsafe( s ) ) ;
        return s ;
    }

    enum path : unsigned { direct, serial, one_task, pool, chunks, num_paths } ;
    constexpr char const * names[num_paths] = { "direct", "serial", "one task", "pool", "chunks" } ;

    struct result
    {
        unsigned tracks, partials ;
        size_t nodes ;
        std::array<double, num_paths> median, p95 ;
    } ;

    bool run( unsigned tracks, unsigned batch, unsigned blocks, std::initializer_list<unsigned> loads,
        auto detail, std::vector<result> & rows )
    {
        bool ok = true ;
        unsigned partials = 0 ;
        float time = 0.0f ;
        float * destination = nullptr ;
        bool scheduled = false ;
        std::binary_semaphore done{ 0 } ;
        std::vector<input *> results ;
        auto * root = make_node( "Clock" ) ;
        auto * merge = make_node( "Merge" ) ;
        std::vector<node *> order{ root } ;
        auto * clock = add_output( root ) ;
        root->set_funk( [&]( node * ) { clock->set_value( time ) ; } ) ;

        auto connect = [&]( node * from, output * src, node * to )
        {
            input * in = motor::shared( input( 0.0f ) ) ;
            to->inputs().add( motor::share_unsafe( in ) ) ;
            ok &= in->connect( motor::share( src ) ) ;
            from->then( motor::share( to ) ) ;
            return in ;
        } ;

        // Keep a topological execution order for the same graph without the scheduler.
        for( unsigned i = 0; i < tracks; ++i )
        {
            auto * prev = root ;
            auto * src = clock ;
            auto stage = [&]( char const * name, auto fn )
            {
                auto * n = make_node( name ) ;
                auto * in = connect( prev, src, n ) ;
                auto * out = add_output( n ) ;
                n->set_funk( [=, &partials]( node * )
                {
                    out->set_value( detail( fn( in->get_value() ), partials ) ) ;
                } ) ;
                order.push_back( n ) ;
                prev = n ;
                src = out ;
            } ;
            stage( "Phase", [i]( float t ) { return phase( t, i ) ; } ) ;
            stage( "Pulse", pulse ) ;
            stage( "Scale", scale ) ;
            results.push_back( connect( prev, src, merge ) ) ;
        }
        order.push_back( merge ) ;
        merge->set_funk( [&]( node * )
        {
            for( unsigned i = 0; i < tracks; ++i ) destination[i] = results[i]->get_value() ;
            if( scheduled ) done.release() ;
        } ) ;
        auto evaluate = [&]( size_t begin, size_t end )
        {
            for( size_t i = begin; i < end; ++i )
            {
                auto * n = order[i] ;
                n->execute() ;
                n->outputs().exchange() ;
            }
        } ;
        auto range_task = [&]( size_t begin, size_t end )
        {
            return motor::concurrent::global_t::make_task(
                [&, begin, end]( motor::concurrent::task_t::task_funk_param_in_t ) { evaluate( begin, end ) ; } ) ;
        } ;
        auto first = root->get_task() ;
        auto last = merge->get_task() ;
        auto single = range_task( 0, order.size() ) ;

        // Same nodes and slots, but schedule whole independent tracks together.
        // The clock must finish before the chunks, and the merge must follow all of them.
        auto start_chunks = range_task( 0, 1 ) ;
        auto end_chunks = range_task( order.size() - 1, order.size() ) ;
        unsigned const count = std::min( tracks, std::max( 1u, std::thread::hardware_concurrency() ) ) ;
        std::vector<motor::concurrent::task_mtr_safe_t> groups ;
        for( unsigned i = 0; i < count; ++i )
        {
            size_t const begin = 1 + 3 * ( i * tracks / count ) ;
            size_t const end = 1 + 3 * ( ( i + 1 ) * tracks / count ) ;
            auto & task = groups.emplace_back( range_task( begin, end ) ) ;
            start_chunks->then( motor::share( task ) ) ;
            task->then( motor::share( end_chunks ) ) ;
        }
        if( !ok ) std::fprintf( stderr, "Slot connection failed\n" ) ;

        std::array<std::vector<float>, num_paths> values ;
        std::array<std::vector<double>, num_paths> samples ;
        for( auto & v : values ) v.resize( batch * tracks ) ;
        std::vector<float> times( batch ) ;

        auto measure = [&]( unsigned mode, unsigned block )
        {
            scheduled = mode != direct && mode != serial ;
            auto & entry = mode == one_task ? single : mode == chunks ? start_chunks : first ;
            auto & completion = mode == one_task ? single : mode == chunks ? end_chunks : last ;
            auto & buffer = values[mode] ;
            std::fill( buffer.begin(), buffer.end(), std::numeric_limits<float>::quiet_NaN() ) ;
            auto const start = timer::now() ;
            for( unsigned tick = 0; tick < batch; ++tick )
            {
                time = times[tick] ;
                destination = buffer.data() + tick * tracks ;
                if( mode == direct )
                {
                    for( unsigned i = 0; i < tracks; ++i )
                    {
                        float const p = detail( phase( time, i ), partials ) ;
                        float const x = detail( pulse( p ), partials ) ;
                        destination[i] = detail( scale( x ), partials ) ;
                    }
                }
                else if( mode == serial ) evaluate( 0, order.size() ) ;
                else
                {
                    motor::concurrent::global_t::schedule( motor::share( entry ),
                        motor::concurrent::schedule_type::pool ) ;
                    if( !done.try_acquire_for( std::chrono::seconds( 5 ) ) )
                    {
                        std::fprintf( stderr, "%s timeout: tracks=%u block=%u tick=%u\n",
                            names[mode], tracks, block, tick ) ;
                        return false ;
                    }
                    // The callback signals before the task restores its incoming count.
                    while( completion->is_executing() ) std::this_thread::yield() ;
                }
            }
            double const us = std::chrono::duration<double, std::micro>( timer::now() - start ).count() ;
            if( block != 0 ) samples[mode].push_back( us / batch ) ;
            return true ;
        } ;

        for( unsigned load : loads )
        {
            partials = load ;
            for( auto & v : samples ) v.clear() ;
            // Block zero warms every path. Rotate the first path in subsequent blocks.
            for( unsigned b = 0; ok && b <= blocks; ++b )
            {
                for( unsigned j = 0; j < batch; ++j )
                    times[j] = float( ( ( b * batch + j ) * 17u ) % 1024u ) / 1024.0f ;
                for( unsigned m = 0; ok && m < num_paths; ++m ) ok = measure( ( b + m ) % num_paths, b ) ;
                for( unsigned m = serial; ok && m < num_paths; ++m )
                    for( unsigned k = 0; k < batch * tracks; ++k )
                    {
                        if( std::abs( values[m][k] - values[direct][k] ) <= 1.0e-6f ) continue ;
                        std::fprintf( stderr, "%s mismatch: partials=%u block=%u tick=%u track=%u expected=%g got=%g\n",
                            names[m], partials, b, k / tracks, k % tracks,
                            values[direct][k], values[m][k] ) ;
                        ok = false ;
                        break ;
                    }
            }
            if( !ok ) break ;
            auto & row = rows.emplace_back() ;
            row.tracks = tracks ;
            row.partials = partials ;
            row.nodes = order.size() ;
            for( unsigned m = 0; m < num_paths; ++m )
            {
                auto & v = samples[m] ;
                std::sort( v.begin(), v.end() ) ;
                row.median[m] = v[blocks / 2] ;
                row.p95[m] = v[( 95 * blocks - 1 ) / 100] ;
            }
        }
        // A pool shutdown stall is distinct from a missing merge during measurement.
        std::printf( "[wire] %u tracks, %zu load levels: stopping pool\n", tracks, loads.size() ) ;
        std::fflush( stdout ) ;
        motor::concurrent::global_t::deinit() ;
        std::printf( "[wire] pool stopped\n" ) ;
        std::fflush( stdout ) ;
        for( auto & task : groups ) task->disconnect() ;
        for( auto & task : groups ) motor::release( motor::move( task ) ) ;
        motor::release( motor::move( start_chunks ) ) ;
        motor::release( motor::move( end_chunks ) ) ;
        motor::release( motor::move( single ) ) ;
        motor::release( motor::move( first ) ) ;
        motor::release( motor::move( last ) ) ;
        for( auto * n : order ) n->disconnect() ;
        for( auto * n : order ) motor::release( motor::move( n ) ) ;
        return ok ;
    }
}

int main( int argc, char ** argv )
{
    bool const smoke = argc == 2 && std::string_view( argv[1] ) == "--smoke" ;
    bool const sweep = argc == 2 && std::string_view( argv[1] ) == "--sweep" ;
    if( argc != 1 && !smoke && !sweep )
    {
        std::fprintf( stderr, "Usage: 05_wire_graph_cost [--smoke|--sweep]\n" ) ;
        return 2 ;
    }
    unsigned const batch = smoke || sweep ? 4 : 32 ;
    unsigned const blocks = smoke ? 3 : sweep ? 25 : 31 ;
    std::vector<result> rows ;
    bool ok = true ;
    if( !sweep )
    {
        auto plain = []( float x, unsigned ) { return x ; } ;
        for( unsigned tracks : { 1u, 4u, 16u, 64u, 256u } )
        {
            if( !ok || ( smoke && tracks > 16 ) ) break ;
            ok = run( tracks, batch, blocks, { 0 }, plain, rows ) ;
        }
        if( smoke && ok ) ok = run( 11, batch, blocks, { 32, 256 }, add_harmonics, rows ) ;
    }
    else
    {
        for( unsigned tracks : { 1u, 4u, 16u, 64u } )
        {
            if( !ok ) break ;
            ok = run( tracks, batch, blocks,
                { 0, 32, 64, 96, 128, 160, 192, 256, 384, 448, 512, 768, 1024, 1536, 2048, 3072 },
                add_harmonics, rows ) ;
        }
    }
    motor::log::global_t::deinit() ;
    bool const clean = motor::memory::global_t::dump_to_std() == 0 ;
    if( !ok || !clean ) return 1 ;

    std::printf( "Wire cost: %u logical CPUs, %u blocks x %u ticks. All values matched.\n",
        std::thread::hardware_concurrency(), blocks, batch ) ;
    std::printf( "Block means in us/tick (p50, p95). us/stage = direct / (3 * tracks).\n" ) ;
    std::printf( "tracks  nodes partials  us/stage" ) ;
    for( auto const * name : names ) std::printf( "  %10s %10s", name, "p95" ) ;
    std::printf( "  serial/pool serial/chunks" ) ;
    for( auto const & row : rows )
    {
        std::printf( "\n%6u %6zu %8u %9.3f", row.tracks, row.nodes, row.partials,
            row.median[direct] / ( 3 * row.tracks ) ) ;
        for( unsigned m = 0; m < num_paths; ++m )
            std::printf( "  %10.4f %10.4f", row.median[m], row.p95[m] ) ;
        std::printf( "  %10.3fx %12.3fx", row.median[serial] / row.median[pool],
            row.median[serial] / row.median[chunks] ) ;
    }
    std::printf( "\n" ) ;
    return 0 ;
}
