#include clientscripts\mp\_utility;

init()
{
    level.waw_global_vision = [];
    level.waw_player_vision = [];
    level.waw_buses = [];
    waw_register_system( "waw2bo2", ::compat_state );
    level thread waw_frames();
}

// ---- sound buses ----

// T4 GetBusCount (t4sp.exe 0x66C970 -> sub_6AF320) counts the named buses of the
// sound driver's bus table (soundaliases/globals/bus.csv), and GetBusName(i)
// (0x66CAC0) returns the i-th name. T6 has neither; the build writes WaW's table
// into level.waw_buses (client_stage BusEnvironment, from the T4 driver globals).
waw_getbuscount()
{
    return level.waw_buses.size;
}

waw_getbusname( index )
{
    return level.waw_buses[index];
}

// ---- T4's script VM where T6's differs (see _waw2bo2_compat.gsc) ----

waw_frames()
{
    level.waw_frame = 0;
    for ( ;; )
    {
        level.waw_frame++;
        wait 0.01;
    }
}

// Client scripts have a millisecond clock: T4's 2.5 s as it is.
waw_watch( where )
{
    now = getrealtime();
    if ( !isdefined( level.waw_frame ) || !isdefined( level.waw_watch_frame ) || level.waw_watch_frame != level.waw_frame )
    {
        level.waw_watch_frame = level.waw_frame;
        level.waw_watch_start = now;
        return;
    }
    if ( now - level.waw_watch_start < 2500 )
        return;
    level.waw_watch_start = now;
    println( "WAW2BO2 potential infinite loop in client script - killing thread: " + where );
    level waittill( "waw2bo2_killed_threads_never_resume" );
}

// T6's client scripts have no isint: "&" is a fault, and so undefined, for
// anything but an int, and "<" for anything but a number.
waw_switch( value )
{
    if ( isdefined( value ) && ( isstring( value ) || waw_int( value ) ) )
        return value;
    return "waw2bo2_no_case";
}

waw_int( value )
{
    bits = value & 0;
    return isdefined( bits );
}

waw_number( value )
{
    below = value < 0;
    return isdefined( below );
}

waw_vector( x, y, z )
{
    if ( !waw_number( x ) || !waw_number( y ) || !waw_number( z ) )
        return undefined;
    return ( x, y, z );
}

// T4 compares arrays by identity: a copy not changed since is the same array,
// two built apart differ. T6's "==" faults on arrays, but its isinarray
// compares elements the way T4's "==" compares arrays (measured, 30 cases).
waw_same_array( a, b )
{
    holder = [];
    holder[0] = a;
    return isinarray( holder, b );
}

waw_equal( a, b )
{
    if ( !isdefined( a ) || !isdefined( b ) || ( !isarray( a ) && !isarray( b ) ) )
        return a == b;
    if ( isarray( a ) && isarray( b ) )
        return waw_same_array( a, b );
    if ( isarray( a ) )
        other = b;
    else
        other = a;
    if ( waw_is_object( other ) )
        return 0;
    return undefined;
}

// Entities, structs and level compare with each other; nothing else does.
waw_is_object( value )
{
    same = value == level;
    return isdefined( same );
}

waw_not_equal( a, b )
{
    same = waw_equal( a, b );
    if ( !isdefined( same ) )
        return undefined;
    return !same;
}

// T6's compiler does not index a call's result (vm_rules GroupedObject).
waw_index( value, key )
{
    return value[key];
}

// T4 reads ".size" of a parenthesized expression; T6's compiler does not
// (vm_rules GroupedObject).
waw_size( value )
{
    return value.size;
}

// T4 orders numbers only; T6 orders strings and localized strings too.
waw_less( a, b )
{
    if ( !waw_number( a ) || !waw_number( b ) )
        return undefined;
    return a < b;
}

waw_greater( a, b )
{
    if ( !waw_number( a ) || !waw_number( b ) )
        return undefined;
    return a > b;
}

waw_less_equal( a, b )
{
    if ( !waw_number( a ) || !waw_number( b ) )
        return undefined;
    return a <= b;
}

waw_greater_equal( a, b )
{
    if ( !waw_number( a ) || !waw_number( b ) )
        return undefined;
    return a >= b;
}

// WaW and BO2 both cap registersystem at 32 systems in script, not in the
// engine. BO2's own systems take part of that, so a map that fits WaW's 32
// lost its last ones ("Max num client systems exceeded").
waw_register_system( name, callback )
{
    if ( !isdefined( level._systemstates ) )
        level._systemstates = [];
    if ( !isdefined( level._systemstates[name] ) )
        level._systemstates[name] = spawnstruct();
    if ( !isdefined( level._systemstates[name].callback ) )
        level._systemstates[name].callback = callback;
}

// compat's one client system (see waw_client_state in _waw2bo2_compat.gsc): "<kind> <state>"
compat_state( localclientnum, message )
{
    if ( !isdefined( message ) || message == "" )
        return;
    space = issubstr( message, " " );
    if ( !space )
        return;
    words = strtok( message, " " );
    kind = words[0];
    state = getsubstr( message, kind.size + 1 );
    if ( kind == "sun" )
        sun_state( localclientnum, state );
    else if ( kind == "vision_global" )
        global_vision_state( localclientnum, state );
    else if ( kind == "vision_player" )
        player_vision_state( localclientnum, state );
}

global_vision_state( localclientnum, state )
{
    if ( state == "" )
        return;
    level.waw_global_vision[localclientnum] = int( state );
    apply_vision( localclientnum );
}

player_vision_state( localclientnum, state )
{
    if ( state == "" )
        return;
    level.waw_player_vision[localclientnum] = int( state );
    apply_vision( localclientnum );
}

apply_vision( localclientnum )
{
    index = 0;
    if ( isdefined( level.waw_global_vision[localclientnum] ) )
        index = level.waw_global_vision[localclientnum];
    if ( isdefined( level.waw_player_vision[localclientnum] ) && level.waw_player_vision[localclientnum] >= 0 )
        index = level.waw_player_vision[localclientnum];
    setdvar( "vc_LUT", index + 1 );
}

// ---- WaW client builtins for the map's own client scripts (clientport) ----

// WaW light intensity scales the light's gamma colour (ComPrimaryLight colour
// = _color * intensity). Converted primary lights are staged linear (colour
// squared, lighting.stage_primary_lights), so the T6 intensity is its square.
waw_setlightintensity( intensity )
{
    self setlightintensity( intensity * intensity );
}

waw_getlightintensity()
{
    return sqrt( self getlightintensity() );
}

// T6 client scripts have no volumetric fog; the server applies the map's
// client fog moments (gscport client_fog_monitors).
waw_client_setvolfog( start, halfway, halfheight, baseheight, r, g, b, transition )
{
}

// T6 syncs client system states itself: BO2's waitforclient has no such call.
waw_syncsystemstates( client )
{
}

// WaW restores splitscreen profile dvars; T6 has no client builtin for it.
waw_updatedvarsfromprofile( client )
{
}

// T6 has no client sound volume query: a WaW fade-out loop ends at once.
// Every alias the map's client scripts play is the map's own (waw/); names
// they build at runtime ("pa_audio_link_" + count) reach the bank here.
waw_client_alias( alias )
{
    if ( getsubstr( alias, 0, 4 ) == "waw/" )
        return alias;
    return "waw/" + alias;
}

// waw_client_sound_debug 1: every sound the map's client scripts start goes
// to the console (WAW CLIENT SOUND), so a probe can see the client side ran.
waw_client_sound_log( kind, alias, origin )
{
    if ( getdvar( "waw_client_sound_debug" ) != "1" )
        return;
    where = "";
    if ( isdefined( origin ) )
        where = " " + origin;
    println( "WAW CLIENT SOUND " + kind + " " + waw_client_alias( alias ) + where );
}

// WaW's client getplayers and getlocalplayers are one function (0x66DD40);
// T6 has only the second.
waw_client_getplayers()
{
    return getlocalplayers();
}

waw_client_playsound( clientnum, alias, origin )
{
    if ( !isdefined( alias ) || alias == "" )
        return -1;
    waw_client_sound_log( "play", alias, origin );
    if ( isdefined( origin ) )
        return playsound( clientnum, waw_client_alias( alias ), origin );
    return playsound( clientnum, waw_client_alias( alias ) );
}

// WaW clientscripts\_audio::playLoopAt: a looping sound on a fake entity of
// its own, returned to the caller (BO2's playloopat takes no client and
// returns nothing).
waw_playloopat( clientnum, alias, origin, fade )
{
    if ( !isdefined( fade ) )
        fade = 0;
    fake_ent = spawnfakeent( clientnum );
    setfakeentorg( clientnum, fake_ent, origin );
    waw_client_sound_log( "loop", alias, origin );
    playloopsound( clientnum, fake_ent, waw_client_alias( alias ), fade );
    return fake_ent;
}

waw_getsoundvolume( id )
{
    return 0;
}

// T4's mapname is the WaW map's name, T6's the converted project's (see waw_getdvar on the
// server); the client level script sets level.waw2bo2_mapname.
waw_client_getdvar( name )
{
    if ( tolower( name ) == "mapname" && isdefined( level.waw2bo2_mapname ) && level.waw2bo2_mapname != "" )
        return level.waw2bo2_mapname;
    return getdvar( name );
}

waw_setclientdvar( name, value )
{
    setdvar( name, value );
}

// WaW script profiler markers.
waw_prof( name )
{
}

// WaW's engine zombie-eye state; T6 actors draw BO2's own eye glow.
waw_haseyes()
{
    return 0;
}

// WaW client SpawnFx + TriggerFX. T6's client spawnfx drops the given axis (a
// createfx effect plays on the default one: Der Riese's eclipse sprite seen
// edge-on) and no stock client script calls it; BO2 plays createfx through
// playfx (clientscripts\mp\_fx create_triggerfx). The returned handle is what
// WaW scripts keep and delete (waw_client_delete stops the effect). It is a
// struct, not a client entity: T6 has 768 client entities per local client
// (CG_Spawn), and a map with many createfx one-shots ran out of them.
waw_spawnfx( clientnum, fx, origin, delay, forward, up )
{
    ent = spawnstruct();
    ent.origin = origin;
    ent.waw_fx_client = clientnum;
    ent.waw_fx = fx;
    ent.waw_fx_delay = delay;
    ent.waw_fx_forward = forward;
    ent.waw_fx_up = up;
    return ent;
}

waw_triggerfx( ent, time )
{
    if ( !isdefined( time ) )
        time = ent.waw_fx_delay;
    if ( getdvar( "waw_client_sound_debug" ) == "1" )
        println( "WAW CLIENT FX trigger " + ent.origin );
    if ( isdefined( ent.waw_fx_playing ) )
        deletefx( ent.waw_fx_client, ent.waw_fx_playing );
    if ( !isdefined( ent.waw_fx_forward ) )
        ent.waw_fx_playing = playfx( ent.waw_fx_client, ent.waw_fx, ent.origin );
    else if ( !isdefined( ent.waw_fx_up ) )
        ent.waw_fx_playing = playfx( ent.waw_fx_client, ent.waw_fx, ent.origin, ent.waw_fx_forward );
    else
        ent.waw_fx_playing = playfx( ent.waw_fx_client, ent.waw_fx, ent.origin, ent.waw_fx_forward, ent.waw_fx_up, time );
}

// The map's client Delete(): a waw_spawnfx handle stops its effect, any other
// entity is deleted as before.
waw_client_delete()
{
    if ( isdefined( self.waw_fx_client ) )
    {
        if ( isdefined( self.waw_fx_playing ) )
            deletefx( self.waw_fx_client, self.waw_fx_playing );
        self.waw_fx_playing = undefined;
        return;
    }
    self delete();
}

// Both sun tweak dvars are SAVED (0x1200): plain setdvar is refused for them.
sun_state( localclientnum, state )
{
    if ( !isdefined( level.waw_saved_sun ) )
    {
        level.waw_saved_sun = spawnstruct();
        level.waw_saved_sun.color = getdvar( #"r_lightTweakSunColor" );
        level.waw_saved_sun.light = getdvar( #"r_lightTweakSunLight" );
    }
    if ( state == "" )
        return;
    if ( state == "reset" )
    {
        setsaveddvar( "r_lightTweakSunColor", level.waw_saved_sun.color );
        setsaveddvar( "r_lightTweakSunLight", level.waw_saved_sun.light );
        return;
    }
    values = strtok( state, " " );
    if ( values.size != 3 )
        return;
    // WaW sun values are gamma; T6 sun light is linear (as the world sun)
    r = float( values[0] ) * float( values[0] );
    g = float( values[1] ) * float( values[1] );
    b = float( values[2] ) * float( values[2] );
    strength = max( r, max( g, b ) );
    color = "0 0 0";
    if ( strength > 0 )
        color = ( r / strength ) + " " + ( g / strength ) + " " + ( b / strength );
    setsaveddvar( "r_lightTweakSunColor", color );
    setsaveddvar( "r_lightTweakSunLight", strength );
}
