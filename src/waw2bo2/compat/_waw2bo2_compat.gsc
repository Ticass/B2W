// waw2bo2 compatibility layer: World at War script API on the BO2 zombies runtime.
//
// Generic for every converted WaW map. gscport.py rewrites references to WaW
// builtins that BO2 lacks (or implements differently) into calls of the waw_*
// functions below; nothing here names a map, an entity or an asset.
// Unsupported behaviour is reported once per API in the console
// ("WAW2BO2 UNSUPPORTED ..."), never hidden.
#include common_scripts\utility;
#include maps\mp\_utility;

waw_oktospawn()
{
    // T4 0x5175F0 admits fewer than four newly spawned entities and checks
    // its per-client snapshot bytes against 800. T6 owns a different packet
    // budget, unavailable to GSC. Conservatively cap script admissions at
    // four per server frame; never return an undefined gameplay predicate.
    frame = gettime();
    if ( !isdefined( level.waw_spawn_budget_frame ) || level.waw_spawn_budget_frame != frame )
    {
        level.waw_spawn_budget_frame = frame;
        level.waw_spawn_budget_requests = 0;
    }
    if ( level.waw_spawn_budget_requests >= 4 )
        return false;
    level.waw_spawn_budget_requests++;
    return true;
}

// WaW GetEnt indexes script_linkname. T6 loads the field but its native
// lookup returns undefined; scan live entities so switch/hinge links retain
// their authored identities, including repeated names for array queries.
waw_getentarray_linkname( value, key )
{
    matches = [];
    entities = getentarray();
    for ( i = 0; i < entities.size; i++ )
        if ( isdefined( entities[i].script_linkname ) && entities[i].script_linkname == value )
            matches[matches.size] = entities[i];
    return matches;
}

waw_getent_linkname( value, key )
{
    matches = waw_getentarray_linkname( value, key );
    if ( matches.size )
        return matches[0];
    return undefined;
}

// T4's VM (0x693E80, opcode 99) kills a thread that loops until 2.5 s have
// passed since the engine entered the VM, with every function it is in, and
// starts the clock again; not while the level's scripts load (0x503300). T6
// has no watchdog and hangs. The translated loops that may never end call
// this every 100 turns. GetUTC, in whole seconds, is the server scripts' only
// clock that runs within a frame: the third tick comes after 2 to 3 s.
waw_watch( where )
{
    now = getutc();
    if ( !isdefined( level.waw_running ) || !isdefined( level.waw_watch_frame ) || level.waw_watch_frame != gettime() )
    {
        level.waw_watch_frame = gettime();
        level.waw_watch_start = now;
        return;
    }
    if ( now - level.waw_watch_start < 3 )
        return;
    level.waw_watch_start = now;
    waw_kill_thread( where );
}

// The thread stays parked: nothing after the loop runs, in it or its callers.
waw_kill_thread( where )
{
    println( "WAW2BO2 potential infinite loop in script - killing thread: " + where );
    level waittill( "waw2bo2_killed_threads_never_resume" );
}

waw_level_running()
{
    waittillframeend;
    level.waw_running = 1;
}

// The rest are differences between the two VMs, measured with one script in
// both games (docs/T4_SCRIPT_LANGUAGE.md).

// T4 runs a switch's default label for a value it cannot switch on ("cannot
// switch on undefined"); T6 runs no label at all.
waw_switch( value )
{
    if ( isdefined( value ) && ( isint( value ) || isstring( value ) ) )
        return value;
    return "waw2bo2_no_case";
}

// A vector part that is not a number: undefined in T4; garbage and a wrong
// script stack in T6.
waw_vector( x, y, z )
{
    if ( !waw_number( x ) || !waw_number( y ) || !waw_number( z ) )
        return undefined;
    return ( x, y, z );
}

waw_number( value )
{
    return isdefined( value ) && ( isint( value ) || isfloat( value ) );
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

waw_not_equal( a, b )
{
    same = waw_equal( a, b );
    if ( !isdefined( same ) )
        return undefined;
    return !same;
}

// Entities, structs and level compare with each other; nothing else does.
waw_is_object( value )
{
    if ( isarray( value ) || isint( value ) || isfloat( value ) || isstring( value ) || isvec( value ) )
        return 0;
    same = value == level;
    return isdefined( same );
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

init()
{
    if ( isdefined( level.waw2bo2_compat_ready ) )
        return;
    level.waw2bo2_compat_ready = 1;
    level thread waw_level_running();
    precachestring( &"waw_hud_reloading" );
    // T4 PM_RegisterDvars (0x40E298/0x40E2CE) defaults, before the map's
    // own init_dvars and any authored overrides. T6 uses 128/300 instead.
    setdvar( "bg_fallDamageMinHeight", 200 );
    setdvar( "bg_fallDamageMaxHeight", 350 );
    // WaW's menus start every zombies session with zombiemode 1 (ui/settings.menu:
    // gametype zom -> "set zombiemode 1"), before any map script runs. Map
    // scripts branch on it before their own init_dvars: _loadout gives a map
    // without the nazi_zombie_ prefix (Clinic of Evil's sanatorium) its
    // zombie loadout only through this dvar. T6 never sets it.
    setdvar( "zombiemode", "1" );
    // T4 CG_RegisterDvars (0x646708, 0x646736): both default to 1 and stay 1
    // unless the player turns blood off. T6 registers neither, so they read 0
    // and WaW's is_mature() dropped the headshot blood and every gib.
    waw_default_dvar( "cg_blood", "1" );
    waw_default_dvar( "cg_mature", "1" );
    // Opt-in console fixes (compat/waw_fixes.json), all off by default.
    maps\mp\waw\_waw2bo2_fixes::register();
    // Converted maps run on Plutonium T6. WaW scorebar libraries use this
    // flag to leave TAB's scoreboard to the native client.
    if ( !isdefined( level.isPlutonium ) )
        level.isPlutonium = 1;
    precacheshader( "waypoint_revive" );
    // Isolation gives even engine-preloaded HUD materials (e.g. white) new
    // names. Register those names before play, not only their zone assets.
    level.waw2bo2_hud_materials = maps\mp\waw\_waw2bo2_hud_materials::table();
    foreach ( material in level.waw2bo2_hud_materials )
        precacheshader( material );
    // T6 zombies defaults perk_weapRateEnhanced on: specialty_rof fires an
    // extra bullet per shot (Double Tap 2.0, also a bullet beside every Ray
    // Gun bolt). WaW's engine default is 0; the map's perks only set the rate.
    setdvar( "perk_weapRateEnhanced", 0 );

    level.waw2bo2_reported = [];
    if ( !isdefined( level.waw_effect ) )
        level.waw_effect = [];
    if ( !isdefined( level.waw2bo2_fx ) )
        level.waw2bo2_fx = [];
    if ( !isdefined( level.waw2bo2_weapons ) )
        level.waw2bo2_weapons = [];
    if ( !isdefined( level.waw2bo2_weapon_names ) )
        level.waw2bo2_weapon_names = [];
    if ( !isdefined( level.waw2bo2_bo2_weapons ) )
        level.waw2bo2_bo2_weapons = [];
    maps\mp\waw\_waw2bo2_assets::init();
    maps\mp\waw\_waw2bo2_destructibles::init();
    waw_destructibles_start();
    maps\mp\waw\_waw2bo2_hint_defaults::init();
    maps\mp\waw\_waw2bo2_bo2weapons::init();
    maps\mp\waw\_waw2bo2_visions::init();
    maps\mp\waw\_waw2bo2_perk_table::init();
    // T6 has 9 client systems (t6zm.exe sub_854C00: index > 8 refused) where T4 had 32, and
    // WaW's own scripts register up to 8 (_load levelNotify/lsm, _music, _busing,
    // _ambientpackage x2, _zombiemode zombify, _collectibles): compat shares one.
    maps\mp\_utility::registerclientsys( "waw2bo2" );
    level.waw2bo2_client_states = [];
    level thread waw_client_states_on_spawn();
    level.waw2bo2_overlay_global = "_identity";
    level thread vision_overlay_players();
    level thread waw_player_fields();
    level thread waw_revive_waypoints();

    level thread stuck_zombie_monitor();
    level thread waw_window_paths();

    level thread waw_zone_bookkeeping();
    level thread waw_window_board_visibility();
    if ( !isdefined( level.zbarrier_zombie_tear_notetrack_override ) )
        level.zbarrier_zombie_tear_notetrack_override = ::waw_window_tear_sound;
}

// WaW's tear anim "board" notetrack runs remove_chunk, which plays the map's
// "break_barrier_piece" sound on the board. BO2's zbarrier board animation
// carries BO2's own tear aliases instead (not in a converted map), so the
// zbarrier notetrack hook plays the map's sound at the window.
waw_window_tear_sound( node, chunk )
{
    if ( isdefined( level.zombie_sounds ) && isdefined( level.zombie_sounds["break_barrier_piece"] ) && isdefined( node.zbarrier ) )
        playsoundatposition( level.zombie_sounds["break_barrier_piece"], node.zbarrier.origin );
}

// Windows are BO2 zbarriers (the approved entity-budget exception). WaW's
// remove_chunk flings a torn board and hides it; BO2 leaves it lying under the
// window in its "open" pose until repaired. Hide a window board once it has
// landed open; BO2's repair (replace_chunk) shows it again and flies it back.
waw_window_board_visibility()
{
    level endon( "end_game" );
    while ( !isdefined( level.exterior_goals ) )
        wait 0.5;
    for ( ;; )
    {
        foreach ( goal in level.exterior_goals )
        {
            barrier = goal.zbarrier;
            if ( !isdefined( barrier ) )
                continue;
            if ( !isdefined( barrier.waw2bo2_hidden ) )
                barrier.waw2bo2_hidden = [];
            for ( i = 0; i < barrier getnumzbarrierpieces(); i++ )
            {
                if ( barrier getzbarrierpiecestate( i ) == "open" )
                {
                    if ( !isdefined( barrier.waw2bo2_hidden[i] ) )
                    {
                        barrier hidezbarrierpiece( i );
                        barrier.waw2bo2_hidden[i] = 1;
                    }
                }
                else
                    barrier.waw2bo2_hidden[i] = undefined;
            }
        }
        wait 0.25;
    }
}

// WaW cuts and restores a window's paths through its clip brush, which BO2's
// blocker_init deletes beside a zbarrier (the carpenter's windows.clip);
// waw_window_paths then follows the chunks instead.
// WaW IsNoTarget reads the entity's FL_NOTARGET flag, which only the notarget
// cheat sets; T6 script cannot read it. An undefined result is a runtime error
// in a T6 condition (it aborted the map's is_player_valid callers), so answer
// what WaW answers outside that cheat.
waw_isnotarget()
{
    return false;
}

// WaW HasCollectible( unlock ) answers whether the host turned that campaign
// collectible cheat on (ui_hostOptions). T6 has no collectibles or host
// options, so none is ever on.
waw_hascollectible( unlock )
{
    return false;
}

// WaW GetDebugDvar/GetDebugDvarInt read a dvar like GetDvar/GetDvarInt (an
// unset dvar reads "" / 0). T6 keeps them client-only; the server reads the
// same dvar through GetDvar.
waw_getdebugdvar( name )
{
    return getdvar( name );
}

waw_getdebugdvarint( name )
{
    return getdvarint( name );
}

// WaW WaterSimEnable toggles the engine's water surface simulation. T6 has no
// water simulation to toggle.
waw_watersimenable( enable )
{
}

// WaW SetExploderId numbers a brush or model exploder so client scripts can
// address it. T6 has no exploder id on entities; keep the number on the entity.
waw_setexploderid( id )
{
    if ( isdefined( self ) )
        self.waw2bo2_exploder_id = id;
}

// WaW ModelHasPhysPreset( model ) answers whether that xmodel carries a physics
// preset. T6 script cannot ask; the converter lists the map's WaW models that
// have one (level.waw2bo2_phys_preset_models, _waw2bo2_assets).
waw_modelhasphyspreset( model )
{
    if ( !isdefined( model ) || !isdefined( level.waw2bo2_phys_preset_models ) )
        return false;
    return isdefined( level.waw2bo2_phys_preset_models[tolower( model )] );
}

// WaW player VisionSetLastStand( vision, time ) sets the vision the engine shows
// while that player is in last stand. T6's VisionSetLastStand is the same engine
// layer as a global call (every downed player); the WaW name resolves to its
// translated rawfile as VisionSetNaked does.
waw_visionsetlaststand( vision, time )
{
    if ( !isdefined( time ) )
        time = 0;
    vision = tolower( vision );
    if ( vision != "" )
    {
        if ( !isdefined( level.waw2bo2_visions ) || !isdefined( level.waw2bo2_visions[vision] ) )
        {
            report( "VISION_ABSENT", vision );
            return;
        }
        vision = level.waw2bo2_visions[vision];
    }
    visionsetlaststand( vision, time );
}

waw_connectpaths()
{
    if ( isdefined( self ) )
        self connectpaths();
}

waw_disconnectpaths()
{
    if ( isdefined( self ) )
        self disconnectpaths();
}

// WaW keeps a boarded window shut to path-finding: its clip brush
// disconnects the window's traversal until every chunk is destroyed and again
// on the first repair (_zombiemode_blockers). T6's blocker_disconnect_paths
// and blocker_connect_paths are empty, and blocker_init deletes the clip
// beside a zbarrier, so zombies already in the playable area outside a window
// (Shi No Numa's swamp walkways) walked its traversal through all six boards
// (measured: find_flesh, zm_traverse_barrier, 6/6 closed). Same rule here.
// Measured in T6: unlinknodes leaves a negotiation link in place; disabling
// the inside end node cuts the traversal (findpath outside -> inside fails)
// while the begin node and the attack spots outside stay reachable. That end
// is the window's own node (paths.split_window_ends): T6 picks a disabled
// nearest node anyway, so disabling the shared hub failed every path to a
// player standing at the window.
waw_window_paths()
{
    level endon( "end_game" );
    while ( !isdefined( level.exterior_goals ) )
        wait 0.05;
    waittillframeend;
    for ( ;; )
    {
        foreach ( goal in level.exterior_goals )
        {
            if ( !isdefined( goal ) || !isdefined( goal.zbarrier ) || !isdefined( goal.neg_start ) || !isdefined( goal.neg_end ) )
                continue;
            open = maps\mp\zombies\_zm_utility::all_chunks_destroyed( goal, goal.barrier_chunks );
            if ( isdefined( goal.waw_path_open ) && goal.waw_path_open == open )
                continue;
            goal.waw_path_open = open;
            setenablenode( goal.neg_end, open );
        }
        wait 0.05;
    }
}

report( api, detail )
{
    key = api;
    if ( isdefined( detail ) )
        key = api + " " + detail;
    if ( !isdefined( level.waw2bo2_reported ) )
        level.waw2bo2_reported = [];
    if ( isdefined( level.waw2bo2_reported[key] ) )
        return;
    level.waw2bo2_reported[key] = 1;
    println( "WAW2BO2 UNSUPPORTED " + key );
}

// WaW setSavedDvar sets a server dvar that is also sent to clients; T6 has
// no such builtin, and its server-side setdvar is the equivalent.
waw_setsaveddvar( dvar, value )
{
    waw_setdvar( dvar, value );
}

// WaW StalingradSpawn: the spawner's actor, created even in view; undefined
// when it fails. T6 has spawnactor(); the rest is what T6 needs for a zombie
// actor (BO2 _zm_utility::spawn_zombie's forcespawn branch): its team, aim
// assist, spawn functions (they run after waittillframeend, so the caller's
// own fields are set first, as in WaW) and its placement at the spawner.
waw_stalingradspawn( force_spawn, flag_debug )
{
    if ( getfreeactorcount() < 1 )
        return undefined;
    guy = self spawnactor();
    if ( !isdefined( guy ) )
        return undefined;
    guy enableaimassist();
    guy.aiteam = level.zombie_team;
    guy clearentityowner();
    level.zombiemeleeplayercounter = 0;
    guy thread maps\mp\zombies\_zm_utility::run_spawn_functions();
    guy forceteleport( self.origin );
    guy show();
    return guy;
}

// WaW DoSpawn: StalingradSpawn unless a player sees the spawn point. Converted
// zombie spawners force their spawn (entities.py), so T6 creates them the same.
waw_dospawn( force_spawn, flag_debug )
{
    return self waw_stalingradspawn( force_spawn, flag_debug );
}

// T6 applies the attacker's custom damage function at the point of a swipe.
// Source contact-kill monitors retain their own proximity checks and kills;
// suppress the competing ASD attack until the monitor returns.
waw_contact_kill_begin()
{
    if ( !isdefined( self.waw_contact_kill_count ) || self.waw_contact_kill_count <= 0 )
    {
        self.waw_contact_kill_count = 0;
        self.waw_contact_previous_damage = undefined;
        if ( isdefined( self.custom_damage_func ) )
            self.waw_contact_previous_damage = self.custom_damage_func;
        self.custom_damage_func = ::waw_contact_kill_damage;
    }
    self.waw_contact_kill_count++;
}

waw_contact_kill_end()
{
    self.waw_contact_kill_count--;
    if ( self.waw_contact_kill_count > 0 )
        return;
    if ( isdefined( self.custom_damage_func ) && self.custom_damage_func == ::waw_contact_kill_damage )
        self.custom_damage_func = self.waw_contact_previous_damage;
    self.waw_contact_previous_damage = undefined;
}

// POI records are [position, owner]. T6's array == is not a location
// comparison (see native _zm_utility::poi_locations_equal).
// "i < undefined.size" is a fault in both games, and a fault does not end a
// loop: WaW's own loops over an undefined array ran until its watchdog killed
// the thread.
waw_array_loop( array )
{
    if ( !isdefined( array ) )
        waw_kill_thread( "array loop" );
}

waw_poi_record_available( array, value )
{
    waw_array_loop( array );
    for ( i = 0; i < array.size; i++ )
        if ( array[i][0] == value[0] )
            return false;
    return true;
}

waw_poi_record_remove( array, value )
{
    result = [];
    waw_array_loop( array );
    for ( i = 0; i < array.size; i++ )
        if ( array[i][0] != value[0] )
            result[result.size] = array[i];
    return result;
}

waw_array_remove( array, value )
{
    result = [];
    waw_array_loop( array );
    for ( i = 0; i < array.size; i++ )
        if ( array[i] != value )
            result[result.size] = array[i];
    return result;
}

waw_contact_kill_damage( victim )
{
    return 0;
}

// WaW utility helper used by the power bridge; BO2 has no function by
// this name. Wait one standard 20 Hz server frame between its notifies.
wait_network_frame()
{
    wait 0.05;
}

// WaW hide_chest hides every piece, including inactive trigger_use entities.
// Restoring only their origin leaves T6's use trigger hidden after relocation.
waw_enable_trigger()
{
    // a window's clip: BO2's blocker_init deletes it beside a zbarrier
    if ( !isdefined( self ) )
        return;
    self maps\mp\zombies\_zm_utility::enable_trigger();
    if ( isdefined( self.classname ) && self.classname == "trigger_use" )
        self show();
}

// WaW replaces the client visibility mask with this one player. T6 only
// clears that player's hidden bit, retaining every previous visible player.
waw_setvisibletoplayer( player )
{
    self setinvisibletoall();
    self setvisibletoplayer( player );
}

// The map's own zone manager owns level.zones (BO2's never starts). BO2 glue
// still running (zbarrier windows, its zone lookups) reads the bookkeeping
// BO2's manager kept beside it: the zone key list, the zones_initialized
// flag and zone_scanning_active, and the active zone names BO2's unitrigger
// loop waits for (the zbarrier windows' repair triggers never activated
// without it). Mirror the map's zones for those readers, refreshed every
// second like BO2's manager does.
waw_zone_bookkeeping()
{
    level.zone_scanning_active = 0;
    // BO2's _zm_zonemgr::init declares the flag (a second flag_init asserts)
    while ( !isdefined( level.flag ) || !isdefined( level.flag["zones_initialized"] ) )
        wait 0.05;
    count = -1;
    while ( true )
    {
        if ( isdefined( level.zones ) && level.zones.size != count )
        {
            count = level.zones.size;
            level.zone_keys = getarraykeys( level.zones );
        }
        // a map without zones has an empty key list, not a wait forever
        if ( isdefined( level.zone_keys ) && !flag( "zones_initialized" ) )
            flag_set( "zones_initialized" );
        if ( isdefined( level.zone_keys ) )
            level.active_zone_names = maps\mp\zombies\_zm_zonemgr::get_active_zone_names();
        wait 1;
    }
}

// WaW's template installs the SP/coop engine callbacks here. T6's Zombies
// gametype already installs its own callbacks; replacing them would bypass
// _zm's player lifecycle and damage handling. Keep this entry point as a
// deliberate no-op. Map damage overrides use the converter's _zm hooks.
waw_setupcallbacks()
{
}

// T6 ground movement can consume an upward impulse before leaving the floor.
// Lift only grounded players receiving an upward launch, then apply the
// source velocity in the same frame. Airborne and non-player calls stay native.
waw_setvelocity( velocity )
{
    if ( isplayer( self ) && velocity[2] > 0 && self isonground() )
        self setorigin( self.origin + ( 0, 0, 1 ) );
    self setvelocity( velocity );
}

// WaW ragdolls a living actor, then kills it (StartRagdoll; LaunchRagdoll;
// DoDamage). T6 only ragdolls a dead actor: every stock caller (thundergun,
// springpad, riotshield) damages first, so a live call is lost and the kill
// plays the normal death animation. Defer ragdoll and launch until the death.
// A WaW ragdoll stops blocking players at once; drop the actor's player
// collision now, as BO2's zombie_ragdoll_then_explode does, so the frame
// before the deferred ragdoll does not leave an invisible wall.
waw_startragdoll( arg )
{
    if ( isai( self ) && isalive( self ) )
    {
        if ( !isdefined( self.waw_ragdoll_pending ) )
        {
            self.waw_ragdoll_pending = 1;
            self setplayercollision( 0 );
            self thread waw_ragdoll_after_death();
            self thread waw_ragdoll_doomed();
        }
        return;
    }
    if ( isdefined( arg ) )
        self startragdoll( arg );
    else
        self startragdoll();
}

waw_launchragdoll( force, bone )
{
    if ( isai( self ) && isalive( self ) )
    {
        self.waw_ragdoll_launch = force;
        self.waw_ragdoll_launch_bone = bone;
        self waw_startragdoll();
        return;
    }
    if ( isdefined( bone ) )
        self launchragdoll( force, bone );
    else
        self launchragdoll( force );
}

// A WaW ragdolled live actor is out of play at once: a limp body thrown by
// the launch until its script kills it (flogger and KF2 0.75 s, bridge 1 s,
// zipline and shield/baby-gun kicks in the same frame; the delayed kills all
// pass no attacker). T6 cannot ragdoll a living actor, so a zombie its script
// did not kill within the frame dies at frame end without an attacker, and
// its body takes the launch. A same-frame kill keeps its own attribution.
waw_ragdoll_doomed()
{
    self endon( "death" );
    waittillframeend;
    if ( isdefined( self ) && isalive( self ) )
        self dodamage( self.health + 666, self.origin );
}

// WaW _zombiemode_utility::enemy_is_dog tests self.type == "dog"; a T6
// zombie dog's type is "zombie_dog" (measured), and _zm_ai_dogs sets isdog.
// Without this the Tesla chain treats dogs as zombies and asks them for
// zombie bones (j_spineupper), which ends the arc thread.
waw_enemy_is_dog()
{
    if ( isdefined( self.isdog ) && self.isdog )
        return true;
    return isdefined( self.type ) && ( self.type == "dog" || self.type == "zombie_dog" );
}

// T6 dogs use BO2's zombie_wolf, whose skeleton differs from WaW's: WaW's
// Tesla arc asks the target for the source's bone (j_spineupper on a dog,
// j_spine1 on a zombie). A missing tag is a runtime error and leaves the
// arc's target position undefined, so that link of the chain never damages
// its target. A bone the model (or an attached model) lacks gives the origin.
waw_gettagorigin( tag )
{
    if ( !isdefined( self.model ) || self.model == "" || waw_model_has_tag( self.model, tag ) )
        return self gettagorigin( tag );
    for ( i = 0; i < self getattachsize(); i++ )
    {
        if ( waw_model_has_tag( self getattachmodelname( i ), tag ) )
            return self gettagorigin( tag );
    }
    return self.origin;
}

waw_model_has_tag( model, tag )
{
    if ( !isdefined( level.waw_model_tags ) )
        level.waw_model_tags = [];
    if ( !isdefined( level.waw_model_tags[model] ) )
    {
        tags = [];
        count = getnumparts( model );
        for ( i = 0; i < count; i++ )
            tags[tolower( getpartname( model, i ) )] = 1;
        level.waw_model_tags[model] = tags;
    }
    return isdefined( level.waw_model_tags[model][tolower( tag )] );
}

// WaW scripts damage their ragdolled actor again after a wait; T6 has
// already removed it at the earlier death (see waw_ragdoll_doomed).
waw_dodamage( amount, origin, attacker, inflictor, hitloc, mod, flags, weapon )
{
    if ( !isdefined( self ) )
        return;
    // WaW's Tesla takes the origin from the arc's source enemy, which a dog's
    // exploding death may already have removed; T6 dodamage needs a vector.
    if ( !isdefined( origin ) )
        origin = self.origin;
    // T4 DoDamage (0x51C8D0 -> 0x4F5D70) defaults both damage entities to
    // worldspawn. T6 accepts an undefined attacker but applies zero damage
    // when later optional arguments are supplied (nukes and headless bleed).
    if ( !isdefined( attacker ) )
        attacker = getentbynum( worldentnumber() );
    if ( !isdefined( inflictor ) )
        inflictor = attacker;
    // T4 truncates the float, then G_Damage clamps damage to at least one.
    // T6 drops zero damage; a 0.4-point bleed otherwise never finishes.
    amount = max( 1, int( amount ) );
    // T4 defaults script damage to an unlocated, unknown hit. T6 otherwise
    // keeps the actor's preceding bullet location (a headless bleed-out
    // inherits the headshot bonus). Explicit source arguments still win.
    if ( !isdefined( hitloc ) )
        hitloc = "none";
    if ( !isdefined( mod ) )
        mod = "MOD_UNKNOWN";
    if ( isdefined( weapon ) )
        self dodamage( amount, origin, attacker, inflictor, hitloc, mod, flags, weapon );
    else if ( isdefined( flags ) )
        self dodamage( amount, origin, attacker, inflictor, hitloc, mod, flags );
    else if ( isdefined( mod ) )
        self dodamage( amount, origin, attacker, inflictor, hitloc, mod );
    else if ( isdefined( hitloc ) )
        self dodamage( amount, origin, attacker, inflictor, hitloc );
    else if ( isdefined( inflictor ) )
        self dodamage( amount, origin, attacker, inflictor );
    else if ( isdefined( attacker ) )
        self dodamage( amount, origin, attacker );
    else
        self dodamage( amount, origin );
}

waw_ragdoll_after_death()
{
    self waittill( "death" );
    // Measured in game: StartRagdoll inside the death notify is ignored even
    // though IsAlive is already false; at the end of the frame it launches.
    waittillframeend;
    if ( !isdefined( self ) )
        return;
    self startragdoll();
    if ( !isdefined( self.waw_ragdoll_launch ) )
        return;
    if ( isdefined( self.waw_ragdoll_launch_bone ) )
        self launchragdoll( self.waw_ragdoll_launch, self.waw_ragdoll_launch_bone );
    else
        self launchragdoll( self.waw_ragdoll_launch );
}

// ---- FX: WaW effect names resolve through the converted asset table ----

waw_loadfx( name )
{
    if ( isdefined( level.waw2bo2_fx ) && isdefined( level.waw2bo2_fx[name] ) )
    {
        loaded = loadfx( level.waw2bo2_fx[name] );
        if ( isdefined( level.waw2bo2_model_overlay_fx ) && isdefined( level.waw2bo2_model_overlay_fx[name] ) )
        {
            if ( !isdefined( level.waw2bo2_model_overlay_ids ) )
                level.waw2bo2_model_overlay_ids = [];
            level.waw2bo2_model_overlay_ids[loaded] = [];
            models = getarraykeys( level.waw2bo2_model_overlay_fx[name] );
            for ( i = 0; i < models.size; i++ )
                level.waw2bo2_model_overlay_ids[loaded][models[i]] = loadfx( level.waw2bo2_model_overlay_fx[name][models[i]] );
        }
        return loaded;
    }
    report( "FX", name );
    return undefined;
}

// BO2 runtime copies (dog rounds) load the same paths WaW's scripts did; the
// map zone carries WaW's converted effect, not BO2's (a Tranzit asset).
waw_loadfx_native( name )
{
    if ( isdefined( level.waw2bo2_fx ) && isdefined( level.waw2bo2_fx[name] ) )
        return waw_loadfx( name );
    return loadfx( name );
}

waw_playfx( fx, origin, forward, up )
{
    if ( !isdefined( fx ) || !isdefined( origin ) )
        return;
    fx = waw_model_overlay_fx( fx, origin );
    if ( isdefined( up ) )
        playfx( fx, origin, forward, up );
    else if ( isdefined( forward ) )
        playfx( fx, origin, forward );
    else
        playfx( fx, origin );
}

// Source effects keep their own IDs in level.waw_effect. Reuse an identical
// model already rendered by a map entity; unmatched effects remain complete.
waw_model_overlay_fx( fx, origin )
{
    if ( !isdefined( level.waw2bo2_model_overlay_ids ) || !isdefined( level.waw2bo2_model_overlay_ids[fx] ) )
        return fx;
    entities = getentarray( "script_model", "classname" );
    for ( i = 0; i < entities.size; i++ )
    {
        ent = entities[i];
        if ( isdefined( ent.model ) && distance( ent.origin, origin ) <= 4
            && isdefined( level.waw2bo2_model_overlay_ids[fx][ent.model] ) )
        {
            if ( !isdefined( level.waw2bo2_model_overlay_logged ) )
                level.waw2bo2_model_overlay_logged = [];
            if ( !isdefined( level.waw2bo2_model_overlay_logged[fx] ) )
            {
                println( "WAW2BO2 FX MODEL REUSE " + ent.model );
                level.waw2bo2_model_overlay_logged[fx] = 1;
            }
            return level.waw2bo2_model_overlay_ids[fx][ent.model];
        }
    }
    println( "WAW2BO2 FX MODEL UNMATCHED id=" + fx + " origin=" + origin );
    return fx;
}

waw_set_zombie_var( var, value, div, is_float )
{
    // WaW: fourth argument is a float flag, third is a divisor.
    // BO2's same-named function uses a float flag followed by a table column.
    // Only source table overrides may replace the authored default.
    if ( isdefined( level.waw_zombie_var_overrides ) && isdefined( level.waw_zombie_var_overrides[var] ) )
    {
        if ( isdefined( is_float ) && is_float )
            value = float( level.waw_zombie_var_overrides[var] );
        else
            value = int( level.waw_zombie_var_overrides[var] );
    }
    if ( isdefined( div ) )
        value = value / div;
    level.zombie_vars[var] = value;
}

// BO2 keeps some zombie vars per team and reads level.zombie_vars[team][var];
// the map's code keeps them global. Called after each source write of one.
waw_team_zombie_var( var )
{
    if ( !isdefined( level.teams ) )
        return;
    foreach ( team in level.teams )
    {
        if ( !isdefined( level.zombie_vars[team] ) )
            level.zombie_vars[team] = [];
        level.zombie_vars[team][var] = level.zombie_vars[var];
    }
}

// T6 MP's entity rope anchors are visual followers, not physical joints.
// Fixed-world source suspensions use an authoritative pendulum. Other models
// retain native physics. This does not replace general rigid-body collision.
// Script kicks give the suspended body the velocity the engine gives a free
// body of the same model: none measurable. Free copies of Peter's and the
// swamp lamp's models launched with forces up to 50000 (centred or 20 units
// off centre) only fell under gravity, never moving sideways. Adding the
// source's +-20 kicks as velocity (no mass, no damping) piled energy up until
// Peter spun around his rope.
waw_physicslaunch( point, impulse )
{
    definition = undefined;
    if ( isdefined( level.waw_rope_suspensions ) && isdefined( self.targetname ) )
        definition = level.waw_rope_suspensions[self.targetname];
    if ( !isdefined( definition ) )
    {
        if ( isdefined( point ) && isdefined( impulse ) )
            self physicslaunch( point, impulse );
        else
            self physicslaunch();
        return;
    }
    if ( !isdefined( self.waw_rope_motion ) )
    {
        state = spawnstruct();
        state.definition = definition;
        state.forward = anglestoforward( self.angles );
        state.up = anglestoup( self.angles );
        state.position = self.origin + state.forward * definition.point[0]
            - anglestoright( self.angles ) * definition.point[1] + state.up * definition.point[2];
        state.rest = vectornormalize( state.position - definition.anchor );
        state.velocity = ( 0, 0, 0 );
        self.waw_rope_motion = state;
        self thread waw_rope_motion();
    }
}

waw_rope_rotate( vector, axis, cosine )
{
    // Rodrigues' shortest rotation from the authored rope direction.
    return vector + vectorcross( axis, vector )
        + vectorcross( axis, vectorcross( axis, vector ) ) / max( 0.0001, 1 + cosine );
}

waw_rope_motion()
{
    self endon( "death" );
    state = self.waw_rope_motion;
    definition = state.definition;
    dt = 0.0125;
    for ( ;; )
    {
        for ( step = 0; step < 4; step++ )
        {
            gravity = getdvarfloat( "phys_gravity" );
            state.velocity += ( 0, 0, gravity ) * dt;
            if ( definition.damp > 0 )
                state.velocity *= max( 0, 1 - definition.damp * dt );
            state.position += state.velocity * dt;
            displacement = state.position - definition.anchor;
            distance = length( displacement );
            if ( distance > definition.length )
            {
                direction = displacement / distance;
                state.position = definition.anchor + direction * definition.length;
                // Remove outward velocity, retaining tangential motion.
                state.velocity -= direction * max( 0, vectordot( state.velocity, direction ) );
            }
        }
        direction = vectornormalize( state.position - definition.anchor );
        axis = vectorcross( state.rest, direction );
        cosine = vectordot( state.rest, direction );
        forward = waw_rope_rotate( state.forward, axis, cosine );
        up = waw_rope_rotate( state.up, axis, cosine );
        angles = vectortoangles( forward );
        roll = vectortoangles( ( vectordot( up, anglestoup( angles ) ),
            vectordot( up, anglestoright( angles ) ), 0 ) );
        angles = ( angles[0], angles[1], angleclamp180( roll[1] ) );
        local_point = definition.point;
        origin = state.position - anglestoforward( angles ) * local_point[0]
            + anglestoright( angles ) * local_point[1] - anglestoup( angles ) * local_point[2];
        self moveto( origin, 0.05 );
        self rotateto( angles, 0.05 );
        wait 0.05;
    }
}

waw_spawn( classname, origin, flags, radius, height )
{
    if ( isdefined( height ) )
        ent = spawn( classname, origin, flags, radius, height );
    else if ( isdefined( radius ) )
        ent = spawn( classname, origin, flags, radius );
    else if ( isdefined( flags ) )
        ent = spawn( classname, origin, flags );
    else
        ent = spawn( classname, origin );
    // T6's spawned radius volumes can overlap live AI without dispatching
    // the WaW AI trigger event. Keep native geometry and player contacts.
    if ( isdefined( ent ) && classname == "trigger_radius" && isdefined( flags ) && ( int( flags ) & 7 ) )
        ent thread waw_radius_ai_contacts( int( flags ) );
    return ent;
}

// Actors a WaW trigger's AI flags (1 axis, 2 allies, 4 neutral) respond to:
// every species of the team, dogs included. T6 getaiarray( team ) returns
// only the team's human species (measured: a zombie_dog is in
// getaispeciesarray( "axis" ) but not in getaiarray( "axis" )), so dogs
// never set off a Bouncing Betty.
waw_trigger_ai( flags )
{
    candidates = [];
    if ( flags & 1 )
        candidates = arraycombine( candidates, getaispeciesarray( "axis", "all" ), 0, 0 );
    if ( flags & 2 )
        candidates = arraycombine( candidates, getaispeciesarray( "allies", "all" ), 0, 0 );
    if ( flags & 4 )
        candidates = arraycombine( candidates, getaispeciesarray( "neutral", "all" ), 0, 0 );
    return candidates;
}

waw_radius_ai_contacts( flags )
{
    self endon( "death" );
    for ( ;; )
    {
        // Allow the source caller to begin its waittill after spawn returns.
        wait 0.05;
        candidates = waw_trigger_ai( flags );
        foreach ( actor in candidates )
            if ( isdefined( actor ) && isalive( actor ) && actor istouching( self ) )
                self notify( "trigger", actor );
    }
}

waw_playfxontag( fx, ent, tag )
{
    if ( !isdefined( fx ) || !isdefined( ent ) )
        return;
    // WaW plays on "tag_origin" of models without that bone (the power-ups'
    // glow on zombie_bomb, whose only bone is fatman); in T6 a missing tag is
    // a runtime error. Play on a tag_origin carrier riding the entity instead.
    if ( isdefined( tag ) && isdefined( ent.model ) && ent.model != "" && !waw_entity_has_tag( ent, tag ) )
    {
        ent = waw_tag_carrier( ent );
        tag = "tag_origin";
    }
    if ( isdefined( level.waw2bo2_bolted_loops ) && isdefined( level.waw2bo2_bolted_loops[fx] ) )
    {
        // T6 needs the new model's tag on the network first: a map spawning
        // its effect carrier and playing on it in one frame gets nothing.
        ent thread waw_bolted_fx( fx, tag );
        return;
    }
    playfxontag( fx, ent, tag );
}

waw_entity_has_tag( ent, tag )
{
    if ( waw_model_has_tag( ent.model, tag ) )
        return 1;
    for ( i = 0; i < ent getattachsize(); i++ )
    {
        if ( waw_model_has_tag( ent getattachmodelname( i ), tag ) )
            return 1;
    }
    return 0;
}

waw_tag_carrier( ent )
{
    if ( isdefined( ent.waw_tag_carrier ) )
        return ent.waw_tag_carrier;
    carrier = spawn( "script_model", ent.origin );
    carrier.angles = ent.angles;
    // The converted WaW tag_origin has no visible mesh. Never hide() the
    // carrier: T6 does not draw effects on a hidden entity's tags (the
    // power-ups lost their glow).
    carrier setmodel( waw_model_name( "tag_origin" ) );
    carrier linkto( ent );
    ent.waw_tag_carrier = carrier;
    level thread waw_tag_carrier_lifetime( carrier, ent );
    return carrier;
}

waw_tag_carrier_lifetime( carrier, ent )
{
    while ( isdefined( ent ) )
        wait 0.1;
    if ( isdefined( carrier ) )
        carrier delete();
}

waw_bolted_fx( fx, tag )
{
    // Played on the tag, never through a spawnfx entity: WaW's effects cost no
    // entity, and one FX entity per looping effect ran Project X's 78 power
    // lights out of T6's 912. Measured on T6: the loop plays for a player who
    // arrives later, follows its parent and ends when the parent is deleted.
    self endon( "death" );
    wait 0.05;
    if ( isdefined( self ) )
        playfxontag( fx, self, tag );
}

waw_playloopedfx( fx, delay, origin, cull, forward, up )
{
    if ( !isdefined( fx ) )
        return undefined;
    if ( !isdefined( cull ) )
        cull = 0;
    if ( !isdefined( forward ) )
        forward = ( 1, 0, 0 );
    if ( !isdefined( up ) )
        up = ( 0, 0, 1 );
    ent = spawnfx( fx, origin, forward, up );
    ent thread waw_loop_fx( delay );
    return ent;
}

waw_loop_fx( delay )
{
    self endon( "death" );
    for (;;)
    {
        triggerfx( self );
        wait( delay );
    }
}

waw_spawnfx( fx, origin, forward, up )
{
    if ( !isdefined( fx ) )
        return undefined;
    if ( isdefined( up ) )
        return spawnfx( fx, origin, forward, up );
    if ( isdefined( forward ) )
        return spawnfx( fx, origin, forward );
    return spawnfx( fx, origin );
}

waw_triggerfx( ent, delay )
{
    if ( !isdefined( ent ) )
        return;
    if ( isdefined( delay ) )
        triggerfx( ent, delay );
    else
        triggerfx( ent );
}

// ---- world lighting / fog ----

// WaW: setVolFog(start, halfway, halfheight, baseheight, r, g, b, transition)
// T6 sub_851590 accepts the same eight parameters, normalizing RGB and
// retaining its magnitude as fogColorScale. Its extended form needs 18;
// a 17-argument call errors and leaves the previous map fog in place.
// WaW lerps gamma colour to its fog colour; T6 lerps linear colour and
// writes sqrt(hdr * result) with the converted world's hdr scale of 1.
waw_setvolfog( start, halfway, halfheight, baseheight, r, g, b, transition )
{
    if ( !isdefined( transition ) )
        transition = 0;
    if ( isdefined( level.waw2bo2_fog_off ) && level.waw2bo2_fog_off )
        return;
    setvolfog( start, halfway, halfheight, baseheight, r * r, g * g, b * b, transition );
}

// BO2 renderer controls live on clients.
waw_setsunlight( r, g, b )
{
    waw_client_state( "sun", r + " " + g + " " + b );
}

waw_resetsunlight()
{
    waw_client_state( "sun", "reset" );
}

// compat's one client system carries "<kind> <state>"; it keeps only the last message, so
// the level-wide states are kept here and sent again to each player that spawns.
waw_client_state( kind, state, player )
{
    if ( isdefined( player ) )
    {
        maps\mp\_utility::setclientsysstate( "waw2bo2", kind + " " + state, player );
        return;
    }
    level.waw2bo2_client_states[kind] = state;
    maps\mp\_utility::setclientsysstate( "waw2bo2", kind + " " + state );
}

waw_client_states_on_spawn()
{
    for ( ;; )
    {
        level waittill( "connected", player );
        player thread waw_client_states_resend();
    }
}

waw_client_states_resend()
{
    self endon( "disconnect" );
    self waittill( "spawned_player" );
    kinds = getarraykeys( level.waw2bo2_client_states );
    for ( i = 0; i < kinds.size; i++ )
        waw_client_state( kinds[i], level.waw2bo2_client_states[kinds[i]], self );
}

// ---- animation ----

// T6 has no StopUseAnimTree; WaW callers clear their animations before it,
// which leaves a T6 script model at its bind pose as well.
waw_stopuseanimtree()
{
}

// WaW ClearAnim's blend time is optional; T6 requires it.
waw_clearanim( animname, time )
{
    if ( !isdefined( time ) )
        time = 0;
    self clearanim( animname, time );
}

// ---- hint strings ----

// WaW stores cost-bearing IDs (default_buy_door_750); BO2 normally stores
// the base ID and substitutes a separate cost. Keep the source registry.
waw_add_zombie_hint( ref, text )
{
    if ( !isdefined( level.waw2bo2_hints ) )
        level.waw2bo2_hints = [];
    precachestring( text );
    level.waw2bo2_hints[ref] = text;
}

// WaW PrecacheString with an undefined string precaches nothing and the
// caller goes on (School registers most powerups with no hint); in T6 it is a
// runtime error that ended the map's init_powerups
waw_precachestring( text )
{
    if ( isdefined( text ) )
        precachestring( text );
}

waw_get_zombie_hint( ref )
{
    if ( isdefined( level.waw2bo2_hints ) && isdefined( level.waw2bo2_hints[ref] ) )
        return level.waw2bo2_hints[ref];
    return maps\mp\zombies\_zm_utility::get_zombie_hint( ref );
}

waw_set_hint_string( ent, default_ref )
{
    ref = default_ref;
    if ( isdefined( ent.script_hint ) )
        ref = ent.script_hint;
    self sethintstring( waw_get_zombie_hint( ref ) );
}

// trem_hintstrings (UGX) re-sent hints every frame through WaW menu client
// dvars because WaW's setHintString did not update; BO2's does, and draws
// &&1 as the use key itself.
waw_native_hintstring( string )
{
    if ( isdefined( string ) )
        self sethintstring( string );
}

// ---- dvars ----

// a dvar T4's engine registers and T6's does not; a value the player set stays
waw_default_dvar( name, value )
{
    if ( getdvar( name ) == "" )
        setdvar( name, value );
}

// T4's mapname is the WaW map's name; T6's is the converted project's. WaW scripts decide
// by it: _load sets level.script from it, and _loadout gives the zombie loadout to a
// "nazi_zombie_" map (else the campaign's default guns).
waw_getdvar( name )
{
    if ( tolower( name ) == "mapname" && isdefined( level.waw2bo2_mapname ) )
        return level.waw2bo2_mapname;
    if ( waw_t6_owned_dvar( name ) && isdefined( level.waw2bo2_dvars ) && isdefined( level.waw2bo2_dvars[tolower( name )] ) )
        return level.waw2bo2_dvars[tolower( name )];
    return getdvar( name );
}

// Gametype dvars WaW's scripts set for their own readers (_zombiemode::main sets
// ui_gametype "zom" for _challenges_coop) that T6's lobby and HUD read as the
// session's gametype: with "zom" the lobby execs zm/gamesettings_zom.cfg and
// PrivateGameLobby.lua indexes a gametype it does not have (LUI error on the
// way back to the menu). WaW's value stays with WaW's scripts.
waw_t6_owned_dvar( name )
{
    lname = tolower( name );
    return lname == "ui_gametype" || lname == "g_gametype";
}

// WaW's _load::all_players_connected sets all_players_are_connected "for use by code": the
// engine ends the loading screen on it. T6 registers the dvar but never reads it (its only
// reference is the registration in t6zm.exe sub_88A0D0); T6 ends the loading screen on
// setinitialplayersconnected() (BO2's _zm::onallplayersready calls it at the same point).
waw_setdvar( name, value )
{
    if ( waw_t6_owned_dvar( name ) )
    {
        if ( !isdefined( level.waw2bo2_dvars ) )
            level.waw2bo2_dvars = [];
        level.waw2bo2_dvars[tolower( name )] = value;
        return;
    }
    setdvar( name, value );
    if ( tolower( name ) == "all_players_are_connected" && value + "" == "1" && !isdefined( level.waw2bo2_players_connected ) )
    {
        level.waw2bo2_players_connected = 1;
        setinitialplayersconnected();
    }
}

// ---- client dvars ----

// WaW sets per-client dvars from the server; BO2 has no such builtin. WaW
// renderer tuning (r_*, sm_*) does not mean the same thing to T6's renderer,
// and cg_*/ui dvars belong to WaW menus. Everything else goes to the server
// dvar (the listen-server host shares it).
waw_setclientdvar( name, value )
{
    lname = tolower( name );
    // T6 caps the global dvar at 12.8 s, but its per-player duration accepts
    // WaW's longer perk durations. Keep these local to the purchasing player.
    if ( lname == "player_sprinttime" && isplayer( self ) )
    {
        self setsprintduration( float( value ) );
        return;
    }
    // r_filmUseTweaks: WaW films with the r_filmTweak* values (CoDWaW
    // sub_6DC1A0), baked at conversion into the "_filmtweak" overlay.
    if ( lname == "r_filmusetweaks" )
    {
        self.waw2bo2_filmtweaks = ( value != "0" && value != "" );
        if ( isdefined( self ) && isplayer( self ) )
            self vision_overlay_update();
        return;
    }
    // r_fog 0 removes WaW's fog; BO2's r_fog is a cheat dvar, so the fog is
    // moved past the view instead and later setVolFog calls stay there.
    if ( lname == "r_fog" )
    {
        level.waw2bo2_fog_off = ( value == "0" );
        if ( level.waw2bo2_fog_off )
            setvolfog( 1000000, 1000001, 1000, 0, 1, 1, 1, 0 );
        return;
    }
    prefix = getsubstr( lname, 0, 3 );
    if ( getsubstr( lname, 0, 2 ) == "r_" || prefix == "sm_" || prefix == "cg_" || prefix == "ui_" || prefix == "bg_" )
    {
        report( "setClientDvar", name );
        return;
    }
    setdvar( name, value );
}

waw_setclientdvars( n1, v1, n2, v2, n3, v3, n4, v4, n5, v5, n6, v6, n7, v7, n8, v8 )
{
    self waw_setclientdvar( n1, v1 );
    if ( isdefined( n2 ) )
        self waw_setclientdvar( n2, v2 );
    if ( isdefined( n3 ) )
        self waw_setclientdvar( n3, v3 );
    if ( isdefined( n4 ) )
        self waw_setclientdvar( n4, v4 );
    if ( isdefined( n5 ) )
        self waw_setclientdvar( n5, v5 );
    if ( isdefined( n6 ) )
        self waw_setclientdvar( n6, v6 );
    if ( isdefined( n7 ) )
        self waw_setclientdvar( n7, v7 );
    if ( isdefined( n8 ) )
        self waw_setclientdvar( n8, v8 );
}

// ---- animations of WaW animtrees that are not converted yet ----
// gscport routes the animation builtins of such scripts here (their %anim
// references become strings); the scripted behaviour runs without the motion.

waw_anim_useanimtree( tree )
{
    report( "XANIM animtree", tree );
}

waw_anim_setanim( animname, weight, time, rate )
{
    report( "XANIM", animname );
}

// T6's scripts have no SetAnimKnob. Its knob fades the clip's siblings out; the
// converted animtrees are flat, so that is the knob's clip before this one.
waw_setanimknob( clip, weight, time, rate )
{
    if ( isai( self ) || !isdefined( clip ) || isstring( clip ) )
    {
        report( "GSC", "setanimknob" );
        return;
    }
    if ( !isdefined( weight ) )
        weight = 1;
    if ( !isdefined( time ) )
        time = 0.2;
    if ( !isdefined( rate ) )
        rate = 1;
    if ( isdefined( self.waw_knob ) && self.waw_knob != clip )
        self clearanim( self.waw_knob, time );
    self.waw_knob = clip;
    self setanim( clip, weight, time, rate );
}

waw_anim_clearanim( animname, time )
{
}

waw_anim_getanimlength( animname )
{
    report( "XANIM", animname );
    return 0.05;
}

waw_anim_animscripted( notifyname, origin, angles, animname, mode, root, rate, blend )
{
    report( "XANIM", animname );
    self thread waw_anim_end( notifyname );
}

// WaW AnimScripted( notify, origin, angles, anim [, mode, root] ). A T6 actor
// plays clips only through its animation states: the converted zombie has the
// state waw_scripted with a substate per WaW clip of its animtree
// (zombiebehavior.SCRIPTED_STATE); its notetracks reach the WaW notify, so the
// map's own DoNoteTracks reads them. Script models keep T6's builtin.
waw_animscripted( notifyname, origin, angles, clip, mode, root )
{
    if ( !isai( self ) )
    {
        // T6 takes no root argument (at most 5)
        if ( isdefined( mode ) )
            self animscripted( notifyname, origin, angles, clip, mode );
        else
            self animscripted( notifyname, origin, angles, clip );
        return;
    }
    // clip k: substate c<k> of state waw_scripted_<k / 60> (T6 allows 64 per state)
    index = maps\mp\waw\_waw2bo2_actor_glue::waw_scripted_index( clip );
    state = undefined;
    if ( isdefined( index ) )
        state = "waw_scripted_" + int( index / 60 );
    if ( !isdefined( state ) || !self hasanimstatefromasd( state ) )
    {
        report( "XANIM", "animscripted on an actor without a waw_scripted substate" );
        self thread waw_anim_end( notifyname );
        return;
    }
    substate = "c" + index;
    // WaW's AnimScripted moves the actor by the clip's root motion, without
    // physics (a rise clip starts 45 units underground); T6 does that for an
    // actor in no-gravity, no-clip mode (as its traversals do)
    self traversemode( "nogravity" );
    self traversemode( "noclip" );
    self animscripted( origin, angles, state, substate );
    self animmode( "noclip" );
    self thread waw_scripted_notes( notifyname );
}

waw_scripted_notes( notifyname )
{
    self endon( "death" );
    self notify( "waw_scripted_notes" );
    self endon( "waw_scripted_notes" );
    for ( ;; )
    {
        self waittill( "waw_scripted_anim", note );
        if ( note == "end" )
            self traversemode( "gravity" );
        self notify( notifyname, note );
        if ( note == "end" )
            return;
    }
}

waw_anim_end( notifyname )
{
    self endon( "death" );
    wait 0.05;
    self notify( notifyname, "end" );
}

// ---- sounds / visions ----

// Converted WaW aliases live in the map's own bank as "waw/<alias>" so they
// never collide with a stock BO2 alias of the same name. An alias the
// conversion lacks plays nothing (as WaW does for an undefined alias) and is
// reported once, instead of letting BO2's same-named sound play.
waw_sound( alias )
{
    if ( !isdefined( alias ) )
        return undefined;
    // level.zombie_sounds holds the map's aliases already bound (waw/music_box)
    if ( getsubstr( alias, 0, 4 ) == "waw/" && soundexists( alias ) )
        return alias;
    name = "waw/" + alias;
    if ( soundexists( name ) )
        return name;
    report( "SOUND", alias );
    return undefined;
}

// WaW: ent playSound( alias, notifyname ) notifies when the sound ends.
waw_playsound( alias, notifyname, stoppable )
{
    name = waw_sound( alias );
    if ( !isdefined( name ) )
    {
        // Nothing plays, so nothing ends: still end it, or a waiter holds its
        // lock for good (one missing quote line silenced every later quote
        // behind level.player_is_speaking).
        if ( isdefined( notifyname ) )
            self thread waw_sound_missing( notifyname );
        return;
    }
    if ( isdefined( notifyname ) )
    {
        self playsoundwithnotify( name, notifyname );
        self thread waw_sound_wait( notifyname );
    }
    else
        self playsound( name );
}

waw_sound_missing( notifyname )
{
    self endon( "death" );
    // A whole frame, never waittillframeend: a map replaying its ambient sound
    // on the notify (Project X's mapsound loops) restarts this in the same
    // frame-end pass and spins forever ("potential infinite loop in script").
    wait 0.05;
    self notify( notifyname );
}

// WaW's IsWaitingOnSound: the entity still has a sound playing whose notify
// has not fired (maps\_utility::delete_on_death_wait_sound waits for it
// before deleting the entity). T6 has no such builtin.
waw_sound_wait( notifyname )
{
    self endon( "death" );
    if ( !isdefined( self.waw2bo2_sounds_waiting ) )
        self.waw2bo2_sounds_waiting = 0;
    self.waw2bo2_sounds_waiting++;
    self waittill( notifyname );
    self.waw2bo2_sounds_waiting--;
}

waw_iswaitingonsound()
{
    return isdefined( self.waw2bo2_sounds_waiting ) && self.waw2bo2_sounds_waiting > 0;
}

waw_playloopsound( alias, fadetime )
{
    name = waw_sound( alias );
    if ( !isdefined( name ) )
        return;
    if ( isdefined( fadetime ) )
        self playloopsound( name, fadetime );
    else
        self playloopsound( name );
}

waw_playsoundatposition( alias, origin )
{
    name = waw_sound( alias );
    if ( isdefined( name ) )
        playsoundatposition( name, origin );
}

waw_playlocalsound( alias )
{
    name = waw_sound( alias );
    if ( isdefined( name ) )
        self playlocalsound( name );
}

waw_playsoundasmaster( alias )
{
    name = waw_sound( alias );
    if ( isdefined( name ) )
        self playsoundasmaster( name );
}

waw_soundexists( alias )
{
    return isdefined( alias ) && soundexists( "waw/" + alias );
}

waw_get_number_variants( prefix )
{
    for ( i = 0; i < 100; i++ )
        if ( !waw_soundexists( prefix + "_" + i ) )
            return i;
    return 100;
}

// WaW SetGoalPos( origin, angles ): once stopped at the goal the actor turns to
// the goal yaw and the engine sends "orientdone" (T4 sub_4C8960 sets the turn
// flag actor+6660, sub_4D5350 notifies). T6 keeps the sender (0x5FFE10, flag
// actor+0x1A0) but its stop handler (0x8FE980) never sets the flag, so a script
// waiting on the notify alone stands still for good: Nacht's tear_into_building.
waw_setgoalpos( origin, angles )
{
    self notify( "waw_new_goal" );
    if ( !isdefined( angles ) )
    {
        self setgoalpos( origin );
        return;
    }
    self setgoalpos( origin, angles );
    self thread waw_goal_orientdone( angles[1] );
}

waw_goal_orientdone( yaw )
{
    self endon( "death" );
    self endon( "waw_new_goal" );
    self waittill( "goal" );
    // WaW's later _zombiemode_spawner::tear_into_building allows the turn 1 second
    for ( i = 0; i < 20; i++ )
    {
        wait 0.05;
        if ( abs( angleclamp180( self.angles[1] - yaw ) ) < 1 )
            break;
    }
    self notify( "orientdone" );
}

// Conversion diagnostic: a zombie that has not moved 32 units in 15 s while
// not traversing is reported once per spot (position, AI state, whether it
// has entered the playable area), so path problems can be located.
stuck_zombie_monitor()
{
    level endon( "end_game" );
    for ( ;; )
    {
        wait 3;
        zombies = getaiarray( level.zombie_team );
        foreach ( zombie in zombies )
        {
            if ( !isalive( zombie ) )
                continue;
            if ( !isdefined( zombie.waw2bo2_last_pos ) || distancesquared( zombie.origin, zombie.waw2bo2_last_pos ) > 1024 || is_true( zombie.is_traversing ) )
            {
                zombie.waw2bo2_last_pos = zombie.origin;
                zombie.waw2bo2_last_time = gettime();
                continue;
            }
            if ( gettime() - zombie.waw2bo2_last_time < 15000 || is_true( zombie.waw2bo2_stuck_reported ) )
                continue;
            zombie.waw2bo2_stuck_reported = 1;
            state = "?";
            if ( isdefined( zombie.ai_state ) )
                state = zombie.ai_state;
            println( "WAW2BO2 STUCK zombie at " + zombie.origin + " ai_state " + state + " entered_playable " + is_true( zombie.completed_emerging_into_playable_area ) );
        }
    }
}

// ---- weapons ----
// level.waw2bo2_weapons (generated in _waw2bo2_assets): every WaW weapon of the
// map -> the weapon mod.ff carries for it, or "" when it is not carried.
// level.waw2bo2_weapon_names is the reverse (BO2 name -> WaW name). A name in
// neither table may be BO2's own (the BO2 framework can hand one to a WaW
// script): it passes through when level.waw2bo2_bo2_weapons (generated in
// _waw2bo2_bo2weapons from the linked mod.ff) lists it. T6 fails on an
// unknown weapon, so any other weapon (an uncarried WaW weapon, or one a mod
// script names but the map does not ship) is reported and the call skipped.

waw_weapon( name )
{
    // WaW's "none" is weapon 0, an empty def (clip 0, class "none"); T6
    // weapon queries reject the name ("Weapon name "none" is not valid")
    if ( !isdefined( name ) || name == "none" )
        return undefined;
    if ( isdefined( level.waw2bo2_weapons ) && isdefined( level.waw2bo2_weapons[name] ) )
    {
        if ( level.waw2bo2_weapons[name] == "" )
        {
            report( "WEAPON", name );
            return undefined;
        }
        return level.waw2bo2_weapons[name];
    }
    // an empty table: the build did not record mod.ff's weapons (lowercase
    // keys: the engine matches weapon names case-insensitively)
    if ( isstring( name ) && isdefined( level.waw2bo2_bo2_weapons ) && level.waw2bo2_bo2_weapons.size && !isdefined( level.waw2bo2_bo2_weapons[tolower( name )] ) )
    {
        report( "WEAPON", name );
        return undefined;
    }
    return name;
}

// BO2 weapon name -> the WaW name the map scripts compare against
waw_weapon_name( weapon )
{
    if ( isdefined( weapon ) && isdefined( level.waw2bo2_weapon_names ) && isdefined( level.waw2bo2_weapon_names[weapon] ) )
        return level.waw2bo2_weapon_names[weapon];
    return weapon;
}

waw_precacheitem( name )
{
    weapon = waw_weapon( name );
    if ( isdefined( weapon ) )
        precacheitem( weapon );
}

// weapon queries take the WaW name; T6 only knows the converted weapon
// (the mystery box cycles GetWeaponModel of WaW names)
waw_getweaponmodel( name, model_index )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return "tag_origin";
    if ( isdefined( model_index ) )
        return getweaponmodel( weapon, model_index );
    return getweaponmodel( weapon );
}

waw_weaponclass( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return "none";
    return weaponclass( weapon );
}

waw_weapontype( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return "none";
    return weapontype( weapon );
}

waw_weaponclipsize( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return weaponclipsize( weapon );
}

waw_weaponmaxammo( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return weaponmaxammo( weapon );
}

waw_weaponstartammo( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return weaponstartammo( weapon );
}

waw_weaponfuellife( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return weaponfuellife( weapon );
}

waw_weaponfiretime( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return weaponfiretime( weapon );
}

waw_weaponreloadtime( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return weaponreloadtime( weapon );
}

waw_weaponissemiauto( name )
{
    weapon = waw_weapon( name );
    return isdefined( weapon ) && weaponissemiauto( weapon );
}

waw_weaponisboltaction( name )
{
    weapon = waw_weapon( name );
    return isdefined( weapon ) && weaponisboltaction( weapon );
}

waw_weaponisgasweapon( name )
{
    weapon = waw_weapon( name );
    return isdefined( weapon ) && weaponisgasweapon( weapon );
}

waw_isweaponcliponly( name )
{
    weapon = waw_weapon( name );
    return isdefined( weapon ) && isweaponcliponly( weapon );
}

waw_isweapondetonationtimed( name )
{
    weapon = waw_weapon( name );
    return isdefined( weapon ) && isweapondetonationtimed( weapon );
}

waw_weaponinventorytype( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return "none";
    return weaponinventorytype( weapon );
}

waw_weaponaltweaponname( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return "none";
    return waw_weapon_name( weaponaltweaponname( weapon ) );
}

waw_weapondualwieldweaponname( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return "none";
    return waw_weapon_name( weapondualwieldweaponname( weapon ) );
}

waw_givestartammo( name )
{
    weapon = waw_weapon( name );
    if ( isdefined( weapon ) )
        self givestartammo( weapon );
}

waw_getfractionstartammo( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return self getfractionstartammo( weapon );
}

waw_getfractionmaxammo( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return self getfractionmaxammo( weapon );
}

waw_giveweapon( name, model_index, a, b )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return;
    if ( isdefined( model_index ) )
        self giveweapon( weapon, model_index );
    else
        self giveweapon( weapon );
}

// Melee is part of every WaW weapon and the Bowie Knife a perk, so
// TakeAllWeapons leaves both; T6's melee is a weapon of its own.
waw_takeallweapons()
{
    if ( !isplayer( self ) )
    {
        self takeallweapons();
        return;
    }
    knife = self hasweapon( "knife_zm" );
    bowie = self hasweapon( "bowie_knife_zm" );
    self takeallweapons();
    if ( knife )
        self giveweapon( "knife_zm" );
    if ( bowie )
        self giveweapon( "bowie_knife_zm" );
}

waw_takeweapon( name )
{
    weapon = waw_weapon( name );
    if ( isdefined( weapon ) )
        self takeweapon( weapon );
}

waw_switchtoweapon( name )
{
    weapon = waw_weapon( name );
    if ( isdefined( weapon ) )
        self switchtoweapon( weapon );
}

waw_switchtooffhand( name )
{
    weapon = waw_weapon( name );
    if ( isdefined( weapon ) )
        self switchtooffhand( weapon );
}

waw_getcurrentoffhand()
{
    return waw_weapon_name( self getcurrentoffhand() );
}

waw_hasweapon( name )
{
    weapon = waw_weapon( name );
    return isdefined( weapon ) && self hasweapon( weapon );
}

// Preserve authored equipment slots and user bindings; only map the weapon
// name and normalize the blank sentinel used to clear a source weapon slot.
waw_setactionslot( slot, type, name )
{
    if ( type == "weapon" )
    {
        // Source buildables clear the slot with a blank weapon sentinel.
        if ( !isdefined( name ) || name == "" || name == " " )
        {
            self setactionslot( slot, "" );
            return;
        }
        weapon = waw_weapon( name );
        if ( isdefined( weapon ) )
            self setactionslot( slot, type, weapon );
        return;
    }
    if ( isdefined( name ) )
        self setactionslot( slot, type, name );
    else
        self setactionslot( slot, type );
}

// A repeated source HUD cleanup must not abort the surrounding buildable
// thread before it restores weapon cycling/offhands. Pass the HUD as an
// argument: an undefined method receiver cannot safely enter this helper.
waw_destroy_hud_elem( element )
{
    if ( isdefined( element ) )
        element maps\mp\gametypes_zm\_hud_util::destroyelem();
}

// The Zombies helper owns its HUD count and uses raw Destroy, rather than
// the HUD utility's parent/child cleanup. Retain that helper on valid HUDs.
waw_destroy_hud( element )
{
    if ( isdefined( element ) )
        element maps\mp\zombies\_zm_utility::destroy_hud();
}

waw_givemaxammo( name )
{
    weapon = waw_weapon( name );
    if ( isdefined( weapon ) )
        self givemaxammo( weapon );
}

waw_setweaponammoclip( name, amount )
{
    weapon = waw_weapon( name );
    if ( isdefined( weapon ) )
        self setweaponammoclip( weapon, amount );
}

waw_setweaponammostock( name, amount )
{
    weapon = waw_weapon( name );
    if ( isdefined( weapon ) )
        self setweaponammostock( weapon, amount );
}

waw_getweaponammoclip( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return self getweaponammoclip( weapon );
}

waw_getweaponammostock( name )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return 0;
    return self getweaponammostock( weapon );
}

// ---- Zombies weapon registration ----
// WaW include_weapon( name, in_box ) / add_zombie_weapon( name, hint, cost,
// weaponVO, variation_count, ammo_cost ) -> BO2 _zm_weapons, whose
// add_zombie_weapon takes ( name, upgrade_name, hint, cost, weaponvo,
// weaponvoresp, ammo_cost ). WaW's Pack-a-Punch upgrades <name> to
// <name>_upgraded; BO2 records that pair on the base weapon.

waw_weapon_known( name )
{
    return isdefined( name ) && isdefined( level.waw2bo2_weapons ) && isdefined( level.waw2bo2_weapons[name] ) && level.waw2bo2_weapons[name] != "";
}

waw_include_weapon( name, in_box, collector, weighting_func )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return;
    if ( !isdefined( in_box ) )
        in_box = 1;
    maps\mp\zombies\_zm_weapons::include_zombie_weapon( weapon, in_box, collector, weighting_func );
    // the map's own registry (its _zombiemode_weapons::include_zombie_weapon,
    // keyed by WaW name) for its box, wall buys and Pack-a-Punch
    if ( isdefined( level.waw_include_zombie_weapon ) )
        [[ level.waw_include_zombie_weapon ]]( name, in_box, weighting_func );
}

waw_add_zombie_weapon( name, hint, cost, weaponvo, variation_count, ammo_cost )
{
    weapon = waw_weapon( name );
    if ( !isdefined( weapon ) )
        return;
    upgrade = undefined;
    if ( waw_weapon_known( name + "_upgraded" ) )
        upgrade = level.waw2bo2_weapons[name + "_upgraded"];
    if ( !isdefined( ammo_cost ) )
        ammo_cost = maps\mp\zombies\_zm_utility::round_up_to_ten( int( cost * 0.5 ) );
    // WaW hints are plain text; BO2 precaches the hint as a localized string.
    // With level.monolingustic_prompt_format (set by include_weapons) BO2
    // builds the wall-buy prompt from the weapon's display name and cost.
    if ( isdefined( hint ) && ( !isstring( hint ) || hint != "" ) )
        report( "WEAPON_HINT (prompt built from display name + cost)", name );
    hint = &"ZOMBIE_WEAPONCOSTONLY";
    if ( !isdefined( weaponvo ) )
        weaponvo = "";
    maps\mp\zombies\_zm_weapons::add_zombie_weapon( weapon, upgrade, hint, cost, weaponvo, "", ammo_cost );
}

// WaW's opaque pause menu covered script HUD; T6's draws under it. WaW HUD
// elements therefore hide in menus (gscport lower_hud_fields does the same
// for explicit hidewheninmenu assignments).
waw_create_simple_hud( client )
{
    hud = maps\mp\zombies\_zm_utility::create_simple_hud( client );
    hud.hidewheninmenu = 1;
    return hud;
}

// WaW helpers pass their current owner to NewHudElem; it still creates a
// server HUD. An explicit player HUD uses NewClientHudElem instead.
waw_newhudelem( owner )
{
    hud = newhudelem();
    hud.hidewheninmenu = 1;
    return hud;
}

waw_newclienthudelem( client )
{
    hud = newclienthudelem( client );
    hud.hidewheninmenu = 1;
    return hud;
}

// The map's effect-only client listeners run on the server (gscport
// client_fx_listeners) and wait for "waw_client_" + msg, a server notify the
// native clientnotify never raises.
// A client waiting on a name it builds at runtime ("tp" + pad) registers no
// system for it; BO2's levelNotify system carries any name (the client glue
// answers it for the names it has no system for).
waw_clientnotify( msg )
{
    if ( getdvar( "waw_client_sound_debug" ) == "1" )
        println( "WAW SERVER CLIENTNOTIFY " + msg + " levelNotify " + ( isdefined( level._clientsys )
            && isdefined( level._clientsys["levelNotify"] ) ) );
    clientnotify( msg );
    if ( isdefined( level._clientsys ) && isdefined( level._clientsys["levelNotify"] ) )
        maps\mp\_utility::setclientsysstate( "levelNotify", msg );
    level notify( "waw_client_" + msg );
}

// A server copy of a client listener spawns its effect once, for everyone.
waw_server_local_players()
{
    players = [];
    players[0] = level;
    return players;
}

// Client script calls in a server copy of a client listener (gsc_api
// client_listener_calls); the local client number is already dropped.
// WaW CSC Spawn( client, origin, classname ) creates a client entity; the
// server entity is networked to every client instead.
waw_client_spawn( origin, classname )
{
    if ( !isdefined( classname ) )
        classname = "script_model";
    return spawn( classname, origin );
}

// A CSC "fake entity" is a client-side sound source placed with
// SetFakeEntOrg; on the server it is a script_origin playing the alias.
waw_client_spawnfakeent()
{
    return spawn( "script_origin", ( 0, 0, 0 ) );
}

waw_client_setfakeentorg( ent, origin )
{
    if ( isdefined( ent ) )
        ent.origin = origin;
}

waw_client_deletefakeent( ent )
{
    if ( isdefined( ent ) )
        ent delete();
}

waw_client_playloopsound( ent, alias, fadetime )
{
    if ( isdefined( ent ) )
        ent waw_playloopsound( alias, fadetime );
}

waw_client_stoploopsound( ent, fadetime )
{
    if ( !isdefined( ent ) )
        return;
    if ( isdefined( fadetime ) )
        ent stoploopsound( fadetime );
    else
        ent stoploopsound();
}

// WaW drops a power-up only where it lands inside a "playable_area" trigger
// (_zombiemode_powerups::powerup_drop). BO2 checks its zone volumes instead,
// which converted maps synthesize around spawner groups, reaching outside.
waw_powerup_drop( drop_point )
{
    areas = getentarray( "playable_area", "targetname" );
    if ( areas.size )
    {
        probe = spawn( "script_model", drop_point + ( 0, 0, 40 ) );
        valid = 0;
        for ( i = 0; i < areas.size; i++ )
        {
            if ( probe istouching( areas[i] ) )
                valid = 1;
        }
        probe delete();
        if ( !valid )
            return;
    }
    maps\mp\zombies\_zm_powerups::powerup_drop( drop_point );
}

// The map's GetArrayKeys( level.zombie_weapons ): its own registry is
// level.waw_zombie_weapons (gscport.WAW_LEVEL_FIELDS); BO2's level.zombie_weapons
// holds BO2's names, which the map's box cannot show or give. Entries only
// BO2 needs (its framework last-stand pistol, native tactical helpers, the
// equipped alt melee) stay out of the map's key lists (the box chooser).
waw_native_only_weapon( name )
{
    if ( !isdefined( level.waw2bo2_native_only_weapons ) )
        level.waw2bo2_native_only_weapons = [];
    level.waw2bo2_native_only_weapons[name] = 1;
}

waw_zombie_weapon_keys()
{
    if ( !isdefined( level.waw_zombie_weapons ) )
        return [];
    keys = getarraykeys( level.waw_zombie_weapons );
    if ( !isdefined( level.waw2bo2_native_only_weapons ) )
        return keys;
    out = [];
    for ( i = 0; i < keys.size; i++ )
    {
        if ( !isdefined( level.waw2bo2_native_only_weapons[keys[i]] ) )
            out[out.size] = keys[i];
    }
    return out;
}

waw_getcurrentweapon()
{
    return waw_weapon_name( self getcurrentweapon() );
}

waw_getweaponslistprimaries()
{
    list = self getweaponslistprimaries();
    for ( i = 0; i < list.size; i++ )
        list[i] = waw_weapon_name( list[i] );
    return list;
}


// WaW _zombiemode's connect handler gives every player a stats array
// (kills/score/downs/revives/perks) that map scripts increment; BO2 has none.
waw_player_fields()
{
    players = getplayers();
    for ( i = 0; i < players.size; i++ )
        players[i] waw_player_stats();
    for ( ;; )
    {
        level waittill( "connected", player );
        player waw_player_stats();
    }
}

waw_player_stats()
{
    if ( !isdefined( self.waw2bo2_grenade_monitor ) )
    {
        self.waw2bo2_grenade_monitor = 1;
        self thread waw_grenade_diagnostics();

        self thread waw_hud_reload_state();
    }
}

// T4's HUD reads the weapon state itself: the low ammo warning is not drawn
// while the weapon reloads (sub_42CDF0, weaponstate 7..11). T6's LUI has no
// weapon state, so the WaW HUD is told when it changes.
waw_hud_reload_state()
{
    self endon( "disconnect" );
    reloading = 0;
    for ( ;; )
    {
        wait 0.05;
        now = self isreloading();
        if ( now == reloading )
            continue;
        reloading = now;
        self luinotifyevent( &"waw_hud_reloading", 1, reloading );
    }
}

// WaW's framework maintains these session counters in stats; T6 keeps
// them in pers. Reads from converted scripts use the native live values.
waw_player_stat( player, key )
{
    native_key = key;
    if ( key == "perks" )
        native_key = "perks_drank";
    else if ( key == "zombie_gibs" )
        native_key = "gibs";
    else if ( key == "score" )
    {
        if ( isdefined( player.score_total ) )
            return player.score_total;
        if ( isdefined( player.stats ) && isdefined( player.stats[key] ) )
            return player.stats[key];
        return 0;
    }
    if ( isdefined( player.pers ) && isdefined( player.pers[native_key] ) )
        return player.pers[native_key];
    if ( isdefined( player.stats ) && isdefined( player.stats[key] ) )
        return player.stats[key];
    return 0;
}

// Record the actual missile selected by the inventory, including after give all.
// Server-side evidence only: model names do not establish client delivery or
// rendering. Observe entity allocation and lifetime without changing missiles.
waw_grenade_diagnostics()
{
    self endon( "disconnect" );
    level endon( "end_game" );
    count = 0;
    for ( ;; )
    {
        self waittill( "grenade_fire", grenade, weapon );
        count++;
        model = "<unset>";
        if ( isdefined( grenade ) && isdefined( grenade.model ) )
            model = grenade.model;
        if ( !isdefined( weapon ) )
            weapon = "<unset>";
        number = -1;
        if ( isdefined( grenade ) )
            number = grenade getentitynumber();
        entities = getentarray();
        println( "WAW2BO2 GRENADE throw=" + count + " weapon=" + weapon + " model=" + model + " entity=" + number + " time=" + gettime() + " script_entities=" + entities.size );
        self thread waw_grenade_lifecycle( grenade, count, weapon, gettime() );
    }
}

waw_grenade_lifecycle( grenade, count, weapon, start )
{
    self endon( "disconnect" );
    level endon( "end_game" );
    wait 0.25;
    if ( isdefined( grenade ) )
    {
        model = "<unset>";
        if ( isdefined( grenade.model ) )
            model = grenade.model;
        println( "WAW2BO2 GRENADE STATE throw=" + count + " weapon=" + weapon + " elapsed=" + ( gettime() - start ) + " entity=" + grenade getentitynumber() + " model=" + model + " origin=" + grenade.origin );
    }
    else
        println( "WAW2BO2 GRENADE STATE throw=" + count + " weapon=" + weapon + " elapsed=" + ( gettime() - start ) + " removed=1" );
}

// WaW's co-op revive marker must also work when BO2's native teammate
// indicator is unavailable. Only actual revive targets get a waypoint;
// custom solo revives and Who's Who fake bodies keep their source HUD.
waw_revive_marker_visible( viewer, target )
{
    if ( !isdefined( viewer ) || !isdefined( target ) || viewer == target )
        return false;
    if ( !isalive( viewer ) || !isalive( target ) )
        return false;
    if ( !isdefined( viewer.sessionstate ) || viewer.sessionstate != "playing" )
        return false;
    if ( !isdefined( viewer.team ) || !isdefined( target.team ) || viewer.team != target.team )
        return false;
    // WaW _laststand::player_is_in_laststand uses the revive trigger.
    // Its playerlaststand never sets BO2's script-only .laststand flag.
    return isdefined( target.revivetrigger );
}

waw_revive_waypoints()
{
    // Keep ownership on the level, so disconnected players do not abort
    // cleanup threads and leave HUD elements behind for their teammates.
    markers = [];
    for ( ;; )
    {
        active = [];
        for ( i = 0; i < markers.size; i++ )
        {
            marker = markers[i];
            if ( waw_revive_marker_visible( marker.viewer, marker.target ) )
                active[active.size] = marker;
            else if ( isdefined( marker.hud ) )
                marker.hud destroy();
        }
        markers = active;
        players = getplayers();
        for ( v = 0; v < players.size; v++ )
        {
            for ( t = 0; t < players.size; t++ )
            {
                viewer = players[v];
                target = players[t];
                if ( !waw_revive_marker_visible( viewer, target ) )
                    continue;
                found = false;
                for ( i = 0; i < markers.size; i++ )
                {
                    if ( markers[i].viewer == viewer && markers[i].target == target )
                    {
                        found = true;
                        break;
                    }
                }
                if ( found )
                    continue;
                marker = spawnstruct();
                marker.viewer = viewer;
                marker.target = target;
                marker.hud = newclienthudelem( viewer );
                marker.hud.alpha = 1;
                marker.hud.archived = 1;
                marker.hud.hidewheninmenu = 1;
                marker.hud.immunetodemogamehudsettings = 1;
                // T6 draws a waypoint at waypointIconWidth * width / 8 (8 is
                // BO2's own objpoint size); WaW's native revive icon is the
                // plain 36-unit waypointIconWidth, so 8x8 matches it.
                marker.hud setshader( "waypoint_revive", 8, 8 );
                marker.hud setwaypoint( 1 );
                markers[markers.size] = marker;
            }
        }
        for ( i = 0; i < markers.size; i++ )
        {
            marker = markers[i];
            marker.hud.x = marker.target.origin[0];
            marker.hud.y = marker.target.origin[1];
            marker.hud.z = marker.target.origin[2] + 40;
        }
        wait 0.1;
    }
}

// WaW film and glow run in a full-screen HUD pass over BO2's resolved frame
// (glow.py): one material per vision, below every other HUD element.
vision_overlay_players()
{
    // players can connect before this runs (the host normally does)
    players = getplayers();
    for ( i = 0; i < players.size; i++ )
        players[i] thread vision_overlay_player();
    for ( ;; )
    {
        level waittill( "connected", player );
        player thread vision_overlay_player();
    }
}

vision_overlay_player()
{
    self endon( "disconnect" );
    if ( !isdefined( level.waw2bo2_vision_overlays ) || isdefined( self.waw2bo2_overlay ) )
        return;
    hud = newclienthudelem( self );
    hud.horzalign = "fullscreen";
    hud.vertalign = "fullscreen";
    hud.x = 0;
    hud.y = 0;
    hud.sort = -10000;
    hud.foreground = 0;
    hud.hidewheninmenu = 0;
    hud.alpha = 1;
    self.waw2bo2_overlay = hud;
    self vision_overlay_update();
}

vision_overlay_update()
{
    if ( !isdefined( self.waw2bo2_overlay ) )
        return;
    vision = level.waw2bo2_overlay_global;
    if ( isdefined( self.waw2bo2_overlay_vision ) )
        vision = self.waw2bo2_overlay_vision;
    if ( isdefined( self.waw2bo2_filmtweaks ) && self.waw2bo2_filmtweaks )
        vision = "_filmtweak";
    if ( !isdefined( level.waw2bo2_vision_overlays[vision] ) )
        vision = "_identity";
    self.waw2bo2_overlay setshader( level.waw2bo2_vision_overlays[vision], 640, 480 );
}

// WaW names resolve to translated rawfiles. T6's player API has a different name.
waw_visionsetnaked( vision, time )
{
    if ( !isdefined( time ) )
        time = 0;
    vision = tolower( vision );
    key = vision;
    index = 0;
    if ( vision != "" )
    {
        if ( !isdefined( level.waw2bo2_visions[vision] ) )
        {
            report( "VISION_ABSENT", vision );
            return;
        }
        index = level.waw2bo2_vision_indices[vision];
        vision = level.waw2bo2_visions[vision];
    }
    if ( isdefined( self ) && isplayer( self ) )
    {
        if ( vision == "" )
            index = -1;
        waw_client_state( "vision_player", "" + index, self );
        self setvisionsetforplayer( vision, time );
        self.waw2bo2_overlay_vision = undefined;
        if ( key != "" )
            self.waw2bo2_overlay_vision = key;
        self vision_overlay_update();
    }
    else
    {
        level.waw2bo2_overlay_global = "_identity";
        if ( key != "" )
            level.waw2bo2_overlay_global = key;
        players = getplayers();
        for ( i = 0; i < players.size; i++ )
            players[i] vision_overlay_update();
        waw_client_state( "vision_global", "" + index );
        if ( vision == "" )
            vision = "waw/_identity";
        visionsetnaked( vision, time );
    }
}

// _waw2bo2_precache precaches the scripts' named models in the first frame;
// a WaW script repeating it later (T6: "precacheModel must be called before
// any wait statements") is then skipped.
waw_precachemodel( name )
{
    name = waw_model_name( name );
    if ( !isdefined( level.waw2bo2_precached ) )
        level.waw2bo2_precached = [];
    if ( isdefined( level.waw2bo2_precached[name] ) )
        return;
    level.waw2bo2_precached[name] = 1;
    precachemodel( name );
}

waw_model_name( name )
{
    if ( !isdefined( level.waw2bo2_model_names ) )
        level.waw2bo2_model_names = maps\mp\waw\_waw2bo2_models::table();
    if ( isdefined( name ) && isdefined( level.waw2bo2_model_names[name] ) )
        return level.waw2bo2_model_names[name];
    return name;
}

waw_setmodel( name )
{
    self setmodel( waw_model_name( name ) );
}

waw_setviewmodel( name )
{
    self setviewmodel( waw_model_name( name ) );
}

waw_attach( name, tag, ignoreCollision )
{
    if ( isdefined( ignoreCollision ) )
    {
        if ( !isdefined( tag ) )
            tag = "";
        return self attach( waw_model_name( name ), tag, ignoreCollision );
    }
    if ( isdefined( tag ) )
        return self attach( waw_model_name( name ), tag );
    return self attach( waw_model_name( name ) );
}

waw_detach( name, tag )
{
    if ( isdefined( tag ) )
        return self detach( waw_model_name( name ), tag );
    return self detach( waw_model_name( name ) );
}

// ---- perks ----

// BO2 already initializes its controllers; source framework init calls in
// the explicit stock-perks mode must not start a second purchase controller.
stock_perks_noop()
{
}

stock_perks_owned_by_bo2( perk )
{
    // give_perk starts native perk_think and updates the native HUD once.
}

stock_perks_no_refund( trigger, perk, cost )
{
    // Opting into stock BO2 purchases also opts into its no-refund behavior.
}

stock_perks_no_money()
{
    self maps\mp\zombies\_zm_audio::create_and_play_dialog( "general", "perk_deny", undefined, 0 );
}
// A known absent source model must not terminate the rest of the source
// thread. Keep the current model; the converter reports the missing asset.
waw_missing_model( name )
{
    report( "XMODEL", name );
}

// T6 SetPerk/HasPerk/UnsetPerk raise "Unknown perk" for a name outside the
// engine's perk table. The build detects the map's names T6 lacks
// (perktable.py: the installed T6 executable's table against the ported
// scripts); the player keeps those in a script-side table instead.
waw_perk_emulated( perk )
{
    return isdefined( level.waw2bo2_emulated_perks ) && isdefined( level.waw2bo2_emulated_perks[perk] );
}

waw_setperk( perk )
{

    if ( !waw_perk_emulated( perk ) )
    {
        // WaW's native Quick Revive only speeds up reviving another player;
        // solo it does nothing, as in WaW (a map's own solo revive is script).
        already_owned = self hasperk( perk );
        self setperk( perk );
        if ( !already_owned && isdefined( level.waw2bo2_perk_granted_callback ) )
            self [[ level.waw2bo2_perk_granted_callback ]]( perk );
        return;
    }
    if ( !isdefined( self.waw2bo2_perks ) )
        self.waw2bo2_perks = [];
    self.waw2bo2_perks[perk] = 1;
    if ( perk == "specialty_altmelee" )
        self waw_altmelee_weapon();
}

// WaW's engine reads specialty_altmelee to melee with the bowie (the map's
// _zombiemode_bowie only sets the perk). T6 melees with the player's melee
// weapon instead: equip BO2's bowie the way BO2's flourish end does
// (_zm_melee_weapon::do_melee_weapon_flourish_end).
waw_altmelee_weapon()
{
    weapon = "bowie_knife_zm";
    if ( self hasweapon( weapon ) )
        return;
    self giveweapon( weapon );
    self maps\mp\zombies\_zm_melee_weapon::change_melee_weapon( weapon, self getcurrentweapon() );
    if ( self hasweapon( "knife_zm" ) )
        self takeweapon( "knife_zm" );
}

// WaW's HUD netfield -86 sends round((scale - 1) * 10) in six bits.
// Its client decodes 1 + bits * 0.1; e.g. source scale 8 displays as 1.6.
waw_fontscale( scale )
{
    encoded = int( floor( ( scale - 1 ) * 10 + 0.5 ) );
    return 1 + ( encoded & 63 ) * 0.1;
}

waw_unsetperk( perk )
{
    if ( !waw_perk_emulated( perk ) )
        self unsetperk( perk );
    else if ( isdefined( self.waw2bo2_perks ) )
        self.waw2bo2_perks[perk] = undefined;
}

// WaW assigns .maxhealth (Jugg: 160). A T6 player's cap lives in its player
// state and only setmaxhealth changes it; AI keep the field.
waw_set_maxhealth( value )
{
    if ( isplayer( self ) )
        self setmaxhealth( value );
    else
        self.maxhealth = value;
}

// WaW's engine field setter for a player's health also sets the player's
// maximum health to the new value (its scripts save .maxhealth around a write
// they do not mean to cap: _gameskill's regen, _collectibles_game). T6 keeps
// the cap, so the setter's effect is applied here; AI have no such setter.
// g_fix_tesla_bug turns the cap write off, as Plutonium T4's dvar does.
waw_set_health( value )
{
    if ( isplayer( self ) && !maps\mp\waw\_waw2bo2_fixes::enabled( "g_fix_tesla_bug" ) )
        self setmaxhealth( value );
    self.health = value;
}

// T4's Spawn (0x67C1B0) gives a player g_player_maxhealth as both health and
// maximum, and RevivePlayer (0x4F3470) gives it back. T6's keep the last
// maximum set, which WaW's last stand leaves at 1.
waw_reset_health()
{
    value = getdvarint( "g_player_maxhealth" );
    if ( value < 10 )
        value = 100;
    self setmaxhealth( value );
    self.health = value;
}

waw_reviveplayer()
{
    self waw_reset_health();
    self reviveplayer();
}

// WaW BloodImpact( bool ); T6 takes "normal", "hero" or "none" and errors on
// anything else, which ended WaW's magic_bullet_shield before its health loop.
waw_bloodimpact( on )
{
    if ( isstring( on ) )
        self bloodimpact( on );
    else if ( on )
        self bloodimpact( "normal" );
    else
        self bloodimpact( "none" );
}

waw_hasperk( perk )
{
    if ( !waw_perk_emulated( perk ) )
        return self hasperk( perk );
    return isdefined( self.waw2bo2_perks ) && isdefined( self.waw2bo2_perks[perk] );
}

// WaW FinishPlayerDamage( ..., sHitLoc, modelIndex, psOffsetTime ); T6's ends
// ( ..., shitloc, psoffsettime, boneindex ) with the same 11 arguments.
waw_finishplayerdamage( einflictor, eattacker, idamage, idflags, smeansofdeath, sweapon, vpoint, vdir, shitloc, modelindex, psoffsettime )
{
    if ( !isdefined( psoffsettime ) )
        psoffsettime = 0;
    self finishplayerdamage( einflictor, eattacker, idamage, idflags, smeansofdeath, sweapon, vpoint, vdir, shitloc, psoffsettime, 0 );
}

// ---- actor damage (engine glue, whole-map level script) ----

// T4's engine damages an actor itself: t4sp.exe registers no actor callback
// (its CodeCallback_ names, from 0x85E970: SaveRestored, StartGameType,
// PlayerConnect/Disconnect/Damage/Killed/Revive/LastStand, LevelNotify,
// DisconnectedDuringLoad), and WaW's zombies read their hits from the
// "damage" notify. T6's engine applies nothing: t6zm.exe (Plutonium)
// sub_4A43F0 only raises CodeCallback_ActorDamage (sub_53A280, handle
// dword_23F9408), so a hit lands only when the callback calls
// finishactordamage. The gametype's main sets BO2's _globallogic_actor
// callbacks, which run BO2's game state the map's framework never starts.
waw_engine_callbacks()
{
    level.callbackactordamage = ::waw_actor_damage;
    level.callbackactorkilled = ::waw_actor_killed;
    precachemenu( "class" );
    level thread waw_engine_players();
    // The map's own callback is level.waw_callbackplayerdamage (the port renames
    // WaW's level.callbackPlayerDamage); T6's CodeCallback_PlayerDamage
    // (BO2 _callbacksetup) dispatches to level.callbackplayerdamage.
    level.callbackplayerdamage = ::waw_player_damage;
}

// T4's G_Damage (t4sp.exe sub_4F5D70) scales damage to a player before the
// script callback sees it: radius damage (iDFlags & 1) by
// player_radiusDamageMultiplier, MOD_MELEE by player_meleeDamageMultiplier,
// anything else but MOD_FALLING by player_damageMultiplier; the result is
// truncated and at least 1. WaW's _gameskill sets those dvars per difficulty
// (melee 100/250), each registered at 1. An AI's melee is its weapon's
// meleeDamage plus 0-4 (sub_54FF60, MOD_MELEE); a weaponless WaW zombie has
// the default weapon (raw weapons/sp/defaultweapon: meleeDamage 150), so 60
// a hit. T6 has none of these dvars and passed the raw hit: one hit downed.
waw_player_damage( einflictor, eattacker, idamage, idflags, smeansofdeath, sweapon, vpoint, vdir, shitloc, timeoffset, boneindex )
{
    // T6's actor melee deals ai_meleeDamage (t6zm.exe dvar) plus a little; T4's
    // deals the actor weapon's meleeDamage plus rand() % 5 (t4sp.exe sub_54FF60)
    if ( smeansofdeath == "MOD_MELEE" && isdefined( eattacker ) && isdefined( eattacker.waw_melee_damage ) )
        idamage = eattacker.waw_melee_damage + randomint( 5 );
    idamage = waw_player_damage_scaled( idamage, idflags, smeansofdeath );
    // before the map installs its callbacks the damage still lands, as T4's
    // CodeCallback_PlayerDamage falls back to _callbackglobal's
    if ( !isdefined( level.waw_callbackplayerdamage ) )
    {
        self finishplayerdamage( einflictor, eattacker, idamage, idflags, smeansofdeath, sweapon, vpoint, vdir, shitloc, timeoffset, boneindex );
        return;
    }
    self [[ level.waw_callbackplayerdamage ]]( einflictor, eattacker, idamage, idflags, smeansofdeath, sweapon, vpoint, vdir, shitloc, timeoffset, boneindex );
}

waw_player_damage_scaled( idamage, idflags, smeansofdeath )
{
    if ( smeansofdeath == "MOD_FALLING" )
        return idamage;
    dvar = "player_damageMultiplier";
    if ( isdefined( idflags ) && ( idflags & 1 ) )
        dvar = "player_radiusDamageMultiplier";
    else if ( smeansofdeath == "MOD_MELEE" )
        dvar = "player_meleeDamageMultiplier";
    // T4 registers each at 1 (sub_4FF700); a map that never sets one keeps that
    scale = 1;
    if ( getdvar( dvar ) != "" )
        scale = getdvarfloat( dvar );
    idamage = int( idamage * scale );
    if ( idamage <= 0 )
        idamage = 1;
    return idamage;
}

// ---- player engine state (engine glue, whole-map level script) ----

// T6 is MP's engine: a client's team, sprint time and pause menu are script
// state that BO2's join path sets on every player, and the whole-map port
// runs WaW's _callbackglobal instead. T4 SP kept them in the engine.
waw_engine_players()
{
    for ( ;; )
    {
        level waittill( "connected", player );
        player waw_engine_player();
    }
}

waw_engine_player()
{
    // T4 SP has no session team (t4sp.exe has no "sessionteam" field): its
    // player is the allies side. BO2 joins each zombies player to allies
    // (_zm_gametype::menuallieszombies).
    self.sessionteam = "allies";
    self.team = "allies";
    // T4's player movement reads the player_sprintTime dvar (t4sp.exe has no
    // setclientplayersprinttime); T6 sprints for the per-client time BO2 sets
    // at connect (_globallogic_player::callback_playerconnect).
    self setclientplayersprinttime( getdvarfloat( "player_sprintTime" ) );
    // The server's sprint allowance is per player in T6 too: every BO2 map sets
    // it in its character setup (zm_nuked, zm_buried, zm_highrise: duration 4,
    // cooldown 0), and a player nothing set it for never sprints (playtest 7:
    // sprint held, issprinting 0). T4 has no per-player allowance: its movement
    // reads the player_sprintTime and player_sprintRechargePause dvars.
    self setsprintduration( getdvarfloat( "player_sprintTime" ) );
    self setsprintcooldown( getdvarfloat( "player_sprintRechargePause" ) );
    // Escape opens the script main menu; waw_menu.lua shows WaW's pause menu
    // inside LUI's "class" menu, the one BO2 sets on join.
    self setclientscriptmainmenu( "class" );
    // T6's zombies HUD starts hidden until script shows it (BO2 _zm::
    // fade_out_intro_screen and zm_on_player_connect set hud_visible); T4 has
    // no UI visibility flags (t4sp.exe has no setclientuivisibilityflag) and
    // always drew its HUD.
    self setclientuivisibilityflag( "hud_visible", 1 );
}

waw_actor_damage( einflictor, eattacker, idamage, idflags, smeansofdeath, sweapon, vpoint, vdir, shitloc, timeoffset, boneindex )
{
    self finishactordamage( einflictor, eattacker, idamage, idflags, smeansofdeath, sweapon, vpoint, vdir, shitloc, timeoffset, boneindex );
}

// T4 ran no script when an actor died: its death is the map's "death" notify.
waw_actor_killed( einflictor, eattacker, idamage, smeansofdeath, sweapon, vdir, shitloc, timeoffset )
{
}

// WaW SetOrigin on a player is a teleport its client never interpolates
// (the teleporter's black room -> mainframe core); see waw_linkto.
waw_setorigin( origin )
{
    if ( isplayer( self ) )
        self dontinterpolate();
    self setorigin( origin );
}

// ---- linked trigger volumes ----

// WaW teleports players by linking them to a script_origin and assigning its
// origin in the same frame (Der Riese's black room); its client shows the jump.
// T6's client interpolates a linked player's move: the view slid ~2000 units
// through the walls in one snapshot. dontinterpolate marks this frame's move
// a teleport, as T6's own scripts do before moving players.
waw_linkto( parent, tag, origin, angles )
{
    if ( isplayer( self ) )
        self dontinterpolate();
    if ( isdefined( angles ) )
        self linkto( parent, tag, origin, angles );
    else if ( isdefined( origin ) )
        self linkto( parent, tag, origin );
    else if ( isdefined( tag ) )
        self linkto( parent, tag );
    else
        self linkto( parent );
    if ( isdefined( self.classname ) && self.classname == "trigger_multiple" )
        self thread waw_linked_trigger_contacts( parent );
}

// WaW tests a linked brush trigger against each entity box with the brush
// rotated by its parent. T6 carries the rotated volume (its absolute bounds
// follow the parent), but a fast-spinning one (Shi No Numa's flogger log,
// ~470 deg/s) misses most contacts its oriented box has with an actor's
// live bounds. While the parent rotates, entities the authored spawnflags
// admit (1 axis, 2 allies, 4 neutral AI, 8 no players) that the engine
// reports as not touching are tested against the oriented box; a contact
// sends the trigger notify WaW would have sent. A still volume is the engine's.
waw_linked_trigger_contacts( parent )
{
    self notify( "waw_linked_trigger_contacts" );
    self endon( "waw_linked_trigger_contacts" );
    self endon( "death" );
    parent endon( "death" );
    mins = self getmins();
    maxs = self getmaxs();
    offset = distance( self.origin, parent.origin );
    flags = 0;
    if ( isdefined( self.spawnflags ) )
        flags = int( self.spawnflags );
    last = self.angles;
    for ( ;; )
    {
        wait 0.05;
        angles = self.angles;
        if ( angles == last )
            continue;
        previous = last;
        last = angles;
        // trigger_off parks the volume far from its parent
        if ( abs( distance( self.origin, parent.origin ) - offset ) > 1000 )
            continue;
        candidates = waw_trigger_ai( flags );
        if ( !( flags & 8 ) )
            candidates = arraycombine( candidates, getplayers(), 0, 0 );
        // A fast rotor (the flogger, ~23 degrees a frame) can pass over an
        // actor between frames: test the angles swept since the last frame.
        steps = [];
        for ( s = 1; s <= 4; s++ )
            steps[steps.size] = waw_lerp_angles( previous, angles, s / 4 );
        foreach ( ent in candidates )
        {
            if ( !isdefined( ent ) || !isalive( ent ) || ent istouching( self ) )
                continue;
            lo = ent getabsmins();
            hi = ent getabsmaxs();
            if ( isai( ent ) )
            {
                // WaW actors are 72 units tall and 15 in radius; T6's zombie
                // bounds are 50 tall, missing hits WaW would register.
                lo = ent.origin + ( -15, -15, 0 );
                hi = ent.origin + ( 15, 15, 72 );
            }
            foreach ( step in steps )
            {
                if ( waw_box_touches_oriented( lo, hi, self.origin, anglestoforward( step ), anglestoright( step ),
                    anglestoup( step ), mins, maxs ) )
                {
                    self notify( "trigger", ent );
                    break;
                }
            }
        }
    }
}

waw_lerp_angles( from, to, t )
{
    out = [];
    for ( i = 0; i < 3; i++ )
    {
        delta = to[i] - from[i];
        while ( delta > 180 )
            delta -= 360;
        while ( delta < -180 )
            delta += 360;
        out[i] = from[i] + delta * t;
    }
    return ( out[0], out[1], out[2] );
}

waw_box_touches_oriented( lo, hi, origin, forward, right, up, mins, maxs )
{
    // A cheap reject on the oriented box's radius, then 27 samples of the
    // entity box (corners, edge/face midpoints, centre).
    centre = ( lo + hi ) * 0.5;
    reach = length( maxs - mins ) * 0.5 + length( hi - lo ) * 0.5;
    if ( distance( centre, origin + forward * ( ( mins[0] + maxs[0] ) * 0.5 )
        - right * ( ( mins[1] + maxs[1] ) * 0.5 ) + up * ( ( mins[2] + maxs[2] ) * 0.5 ) ) > reach )
        return false;
    for ( i = 0; i < 3; i++ )
    {
        for ( j = 0; j < 3; j++ )
        {
            for ( k = 0; k < 3; k++ )
            {
                point = ( lo[0] + ( hi[0] - lo[0] ) * i * 0.5, lo[1] + ( hi[1] - lo[1] ) * j * 0.5,
                    lo[2] + ( hi[2] - lo[2] ) * k * 0.5 );
                delta = point - origin;
                x = vectordot( delta, forward );
                y = 0 - vectordot( delta, right );
                z = vectordot( delta, up );
                if ( x >= mins[0] && x <= maxs[0] && y >= mins[1] && y <= maxs[1] && z >= mins[2] && z <= maxs[2] )
                    return true;
            }
        }
    }
    return false;
}

// A HUD material name built at run time ("hud_chalk_" + n): converted
// materials renamed out of BO2's names resolve through the generated table.
waw_hud_material( name )
{
    if ( !isdefined( level.waw2bo2_hud_materials ) )
        level.waw2bo2_hud_materials = maps\mp\waw\_waw2bo2_hud_materials::table();
    if ( isdefined( name ) && isdefined( level.waw2bo2_hud_materials[name] ) )
        return level.waw2bo2_hud_materials[name];
    return name;
}

// ---- WaW dog rounds (gsc_api zombie_runtime dog_rounds) ----

// BO2's _zm_ai_dogs runs the rounds; the source keeps spawn selection and health.
waw_dog_rounds( spawn_logic, source_health, enable_rounds )
{
    if ( isdefined( spawn_logic ) )
    {
        level.waw_dog_spawn_logic = spawn_logic;
        level.dog_spawn_func = ::waw_dog_spawn_location;
    }
    if ( isdefined( source_health ) && isdefined( level.dog_spawners ) )
    {
        level.waw_dog_source_health = source_health;
        // after BO2's dog_init, which set the native table's health
        array_thread( level.dog_spawners, maps\mp\zombies\_zm_utility::add_spawn_function, ::waw_dog_source_health );
    }
    [[ enable_rounds ]]();
}

// WaW picks among the dog spawners the map has opened (add_area_dog_spawners
// fills level.enemy_dog_spawns as areas unlock), not every dog spawner.
// Ported WaW code reads that list as level.waw_enemy_dog_spawns.
waw_dog_spawn_location( spawners, favorite_enemy )
{
    if ( isdefined( level.waw_enemy_dog_spawns ) && level.waw_enemy_dog_spawns.size > 0 )
        spawners = level.waw_enemy_dog_spawns;
    return [[ level.waw_dog_spawn_logic ]]( spawners, favorite_enemy );
}

waw_dog_source_health()
{
    [[ level.waw_dog_source_health ]]();
    self.maxhealth = level.dog_health;
    self.health = level.dog_health;
}

// ---- WaW framework calls with WaW semantics ----

// ---- miscellaneous WaW builtins ----

// The map's own string tables (its zones and patch: mp/zombiemode.csv holds
// costs and zombie vars) ship as waw/<path>; WaW code reads them, never BO2's
// table of the same name (level.waw2bo2_tables, _waw2bo2_assets).
waw_table( table )
{
    if ( isdefined( level.waw2bo2_tables ) && isdefined( table ) && isdefined( level.waw2bo2_tables[tolower( table )] ) )
        return level.waw2bo2_tables[tolower( table )];
    return table;
}

waw_tablelookup( table, search_column, search_value, return_column )
{
    return tablelookup( waw_table( table ), search_column, search_value, return_column );
}

waw_tablelookupistring( table, search_column, search_value, return_column )
{
    return tablelookupistring( waw_table( table ), search_column, search_value, return_column );
}

// The native AI's point awards (owned _waw2bo2_spawner) go to the map's own
// _zombiemode_score::player_add_points for the events WaW scores: a kill and
// a hit (WaW has one hit event; BO2's light-hit split is its own). Events WaW
// never scores (BO2 barrier rebuild, power-up grants) stay BO2's.
waw_player_add_points( event, mod, hit_location, is_dog, zombie_team, damage_weapon )
{
    if ( isdefined( level.waw_player_add_points ) )
    {
        if ( event == "death" || event == "damage" || event == "damage_ads" )
        {
            self [[ level.waw_player_add_points ]]( event, mod, hit_location, is_dog );
            return;
        }
        if ( event == "damage_light" )
        {
            self [[ level.waw_player_add_points ]]( "damage", mod, hit_location, is_dog );
            return;
        }
    }
    self maps\mp\zombies\_zm_score::player_add_points( event, mod, hit_location, is_dog, zombie_team, damage_weapon );
}

// WaW's isdefined( player.is_drinking ) on BO2's drink counter (0 = idle).
waw_is_drinking( player )
{
    return isdefined( player.is_drinking ) && player.is_drinking > 0;
}

waw_being_revived( player )
{
    // Source custom revive handlers can own this state too.
    if ( isdefined( player.being_revived ) && player.being_revived )
        return true;
    return isdefined( player.revivetrigger ) &&
        isdefined( player.revivetrigger.beingrevived ) &&
        player.revivetrigger.beingrevived;
}

waw_getcurrentweaponclipammo()
{
    return self getweaponammoclip( self getcurrentweapon() );
}

waw_assertex( condition, message )
{
}

// WaW animscripts\dog_init fills anim.dogAnims, the tables WaW's raw-animation
// dog scripts play. A T6 dog plays its animation state machine instead (the
// traversal table is converted by traversals.py), so nothing reads them.
waw_dog_animation_tables()
{
}

waw_dog_animation_set( animset )
{
}

// WaW bbPrint( format, args... ) writes a telemetry line; T6's bbprint takes
// ( table, format, args... ), so a WaW call hands T6 a number as its format.
// Telemetry only (no gameplay): the source loop's call must not stop it.
waw_bbprint( format, a, b, c, d, e, f, g )
{
}

waw_getstat( index )
{
    report( "getStat" );
    return 0;
}

waw_setstat( index, value )
{
    report( "setStat" );
}

waw_settimescale( scale )
{
    report( "SetTimeScale" );
}

waw_playerpositionvalid( ent )
{
    return 1;
}

// ---- WaW destructibles (engine semantics) ----
// WaW's engine breaks a destructible piece by piece: each piece has health and
// up to five stages, a stage per model, and the stage is the first whose
// breakHealth * health the piece still has (t4sp 0x56E1C0). BO2's destructibles
// show bones of one model, so the map's models stay and this runs WaW's rules
// on the table _waw2bo2_destructibles generates from the map's DestructibleDefs.
waw_destructible_def( name, base )
{
    definition = spawnstruct();
    definition.name = name;
    definition.base = base;
    definition.pieces = [];
    if ( isdefined( base ) )
        waw_precachemodel( base );
    level.waw_destructible_defs[name] = definition;
    return definition;
}

waw_destructible_piece( bone, parent, parentpercent, bulletscale, explosivescale, transfer, health )
{
    piece = spawnstruct();
    piece.bone = bone;
    piece.parent = parent;
    piece.parentpercent = parentpercent;
    piece.bulletscale = bulletscale;
    piece.explosivescale = explosivescale;
    piece.transfer = transfer;
    piece.health = health;
    piece.stages = [];
    self.pieces[self.pieces.size] = piece;
    return piece;
}

waw_destructible_stage( model, breakhealth, flags, effect, sound, notifyname, loopsound, spawn0, spawn1, spawn2 )
{
    stage = spawnstruct();
    stage.model = model;
    stage.breakhealth = breakhealth;
    stage.flags = flags;
    if ( isdefined( effect ) )
        stage.effect = waw_loadfx( effect );
    stage.sound = sound;
    stage.notifyname = notifyname;
    stage.loopsound = loopsound;
    stage.spawn = [];
    spawned = [];
    spawned[0] = spawn0;
    spawned[1] = spawn1;
    spawned[2] = spawn2;
    foreach ( name in spawned )
        if ( isdefined( name ) )
        {
            waw_precachemodel( name );
            stage.spawn[stage.spawn.size] = name;
        }
    waw_precachemodel( model );
    self.stages[self.stages.size] = stage;
}

waw_destructible_place( origin, name )
{
    place = spawnstruct();
    place.origin = origin;
    place.name = name;
    return place;
}

// Runs before the map's main(): its _destructible::setup_destructibles reads
// destructibledef there, and threads the fire and explosion on it.
waw_destructibles_start()
{
    if ( !isdefined( level.waw_destructibles_placed ) || !level.waw_destructibles_placed.size )
        return;
    models = getentarray( "script_model", "classname" );
    foreach ( place in level.waw_destructibles_placed )
    {
        definition = level.waw_destructible_defs[place.name];
        foreach ( ent in models )
            if ( !isdefined( ent.waw_destructible ) && distancesquared( ent.origin, place.origin ) < 1 )
            {
                ent.waw_destructible = definition;
                // the converter takes the key off the entity, T6 would look its own asset up
                ent.destructibledef = place.name;
                // t4sp 0x56E30C: the entity starts with its first piece's health
                ent.health = definition.pieces[0].health;
                ent thread waw_destructible_think();
                break;
            }
    }
}

// t4sp 0x56E1C0
waw_destructible_stage_for( index, health )
{
    piece = self.waw_destructible.pieces[index];
    stage = 0;
    for ( ;; )
    {
        fraction = 0;
        if ( stage < piece.stages.size )
            fraction = piece.stages[stage].breakhealth;
        if ( !( health < fraction * piece.health ) )
            break;
        if ( stage >= piece.stages.size )
        {
            if ( index == 0 )
                return stage - 1;
            return -1;
        }
        stage++;
        if ( stage >= 5 )
            return -1;
    }
    if ( stage >= piece.stages.size )
        return -1;
    return stage;
}

waw_destructible_think()
{
    // no endon death: at 0 health the engine notifies it, and the pieces still break
    definition = self.waw_destructible;
    self.waw_piece_health = [];
    self.waw_piece_model = [];
    for ( i = 0; i < definition.pieces.size; i++ )
        self.waw_piece_health[i] = definition.pieces[i].health;
    self.waw_pieces_shown = 0;
    self setcandamage( 1 );
    for ( ;; )
    {
        self waittill( "damage", amount, attacker, direction, point, type );
        if ( !isdefined( direction ) )
            direction = ( 0, 0, 1 );
        if ( !self.waw_pieces_shown )
            self waw_destructible_show_pieces();
        if ( !isdefined( self ) )
            return;
        splash = type == "MOD_GRENADE_SPLASH" || type == "MOD_PROJECTILE_SPLASH" || type == "MOD_EXPLOSIVE";
        if ( splash )
        {
            // t4sp 0x56EC70: radius damage reaches every piece, at the explosive scale
            // and the entity by the piece that passes the most on (0x56F4B4)
            passed = 0;
            for ( i = 0; i < definition.pieces.size; i++ )
            {
                piece = definition.pieces[i];
                passed = max( passed, amount * piece.explosivescale * piece.transfer );
                self waw_destructible_damage( i, int( amount * piece.explosivescale ), type, direction, attacker );
            }
            self waw_destructible_entity_damage( amount, int( passed ) );
            continue;
        }
        // t4sp 0x56F950: the piece hit; projectiles and grenades at the explosive scale
        index = self waw_destructible_piece_at( point );
        piece = definition.pieces[index];
        scale = piece.bulletscale;
        if ( type == "MOD_GRENADE" || type == "MOD_PROJECTILE" )
            scale = piece.explosivescale;
        self waw_destructible_damage( index, int( amount * scale ), type, direction, attacker );
        // t4sp 0x56FBA9
        self waw_destructible_entity_damage( amount, int( int( amount * scale ) * piece.transfer ) );
    }
}

// WaW's entity loses what its pieces pass on; T6 took the whole hit off already.
// The difference goes back, so health a map's script changed meanwhile stands.
waw_destructible_entity_damage( amount, passed )
{
    if ( passed != amount )
        self.health += amount - passed;
}

// the base model until the first damage, then the pieces (t4sp 0x5717F0)
waw_destructible_show_pieces()
{
    definition = self.waw_destructible;
    self.waw_pieces_shown = 1;
    self waw_destructible_set_model( 0, self waw_destructible_stage_for( 0, self.waw_piece_health[0] ) );
    // the new model's bones exist on the next frame
    wait 0.05;
    for ( i = 1; i < definition.pieces.size; i++ )
        self waw_destructible_set_model( i, self waw_destructible_stage_for( i, self.waw_piece_health[i] ) );
}

waw_destructible_set_model( index, stage )
{
    piece = self.waw_destructible.pieces[index];
    model = undefined;
    if ( stage >= 0 )
        model = waw_model_name( piece.stages[stage].model );
    if ( index == 0 )
    {
        if ( isdefined( model ) && model != self.model )
        {
            self setmodel( model );
            // what hung on the old model's bones hangs again on the new one's
            if ( self.waw_pieces_shown )
                self thread waw_destructible_reattach();
        }
        return;
    }
    if ( isdefined( self.waw_piece_model[index] ) )
    {
        if ( isdefined( model ) && model == self.waw_piece_model[index] )
            return;
        self waw_destructible_detach( index );
    }
    if ( isdefined( model ) )
        self waw_destructible_attach( index, model );
}

// BO2 attaches at most 19 models to an entity (WaW's truck has 21 pieces on
// its body): the rest hang on the bone as entities of their own.
waw_destructible_attach( index, model )
{
    bone = self.waw_destructible.pieces[index].bone;
    if ( !isdefined( self.waw_piece_entity ) )
        self.waw_piece_entity = [];
    attached = 0;
    foreach ( i, name in self.waw_piece_model )
        if ( !isdefined( self.waw_piece_entity[i] ) )
            attached++;
    if ( attached < 19 )
    {
        if ( isdefined( bone ) )
            self attach( model, bone );
        else
            self attach( model );
    }
    else
    {
        tag = bone;
        if ( !isdefined( tag ) )
            tag = "tag_origin";
        part = spawn( "script_model", self gettagorigin( tag ) );
        part.angles = self gettagangles( tag );
        part setmodel( model );
        part linkto( self, tag );
        self.waw_piece_entity[index] = part;
    }
    self.waw_piece_model[index] = model;
}

waw_destructible_detach( index )
{
    if ( isdefined( self.waw_piece_entity ) && isdefined( self.waw_piece_entity[index] ) )
    {
        self.waw_piece_entity[index] delete();
        self.waw_piece_entity[index] = undefined;
    }
    else if ( isdefined( self.waw_destructible.pieces[index].bone ) )
        self detach( self.waw_piece_model[index], self.waw_destructible.pieces[index].bone );
    else
        self detach( self.waw_piece_model[index] );
    self.waw_piece_model[index] = undefined;
}

waw_destructible_reattach()
{
    attached = self.waw_piece_model;
    foreach ( index, model in attached )
        self waw_destructible_detach( index );
    wait 0.05;
    if ( !isdefined( self ) )
        return;
    foreach ( index, model in attached )
        if ( !isdefined( self.waw_piece_model[index] ) )
            self waw_destructible_attach( index, model );
}

waw_destructible_piece_origin( index )
{
    piece = self.waw_destructible.pieces[index];
    if ( isdefined( piece.bone ) )
    {
        origin = self gettagorigin( piece.bone );
        if ( isdefined( origin ) )
            return origin;
    }
    return self.origin;
}

// The traced part picks the piece in WaW; BO2 traces the entity's box, so the
// piece is the one attached nearest the hit, the later of equals (WaW's glass
// over its frame).
waw_destructible_piece_at( point )
{
    best = 0;
    if ( !isdefined( point ) )
        return best;
    distance = undefined;
    for ( i = 0; i < self.waw_destructible.pieces.size; i++ )
    {
        if ( i && !isdefined( self.waw_piece_model[i] ) )
            continue;
        d = distancesquared( point, self waw_destructible_piece_origin( i ) );
        if ( !isdefined( distance ) || d <= distance )
        {
            distance = d;
            best = i;
        }
    }
    return best;
}

// t4sp 0x56E890
waw_destructible_damage( index, amount, type, direction, attacker )
{
    definition = self.waw_destructible;
    piece = definition.pieces[index];
    old = self.waw_piece_health[index];
    health = old - amount;
    if ( health < -1 )
        health = -1;
    current = self waw_destructible_stage_for( index, old );
    target = self waw_destructible_stage_for( index, health );
    explosive = type == "MOD_GRENADE_SPLASH" || type == "MOD_PROJECTILE_SPLASH" || type == "MOD_EXPLOSIVE";
    if ( !explosive )
    {
        // a stage flagged 1 is only entered by explosive damage
        if ( current >= 0 && ( piece.stages[current].flags & 1 ) )
            return;
        last = target;
        if ( last < 0 )
            last = piece.stages.size - 1;
        for ( k = current + 1; k <= last; k++ )
            if ( piece.stages[k].flags & 1 )
            {
                health = int( piece.health * piece.stages[k].breakhealth ) + 1;
                target = self waw_destructible_stage_for( index, health );
                break;
            }
    }
    self.waw_piece_health[index] = health;
    if ( current != target && current >= 0 )
    {
        if ( isdefined( piece.stages[current].notifyname ) )
            self notify( "broken", piece.stages[current].notifyname, attacker );
        if ( index == 0 )
        {
            self stoploopsound();
            if ( target >= 0 && isdefined( piece.stages[target].loopsound ) )
                self waw_playloopsound( piece.stages[target].loopsound );
        }
        // every stage left plays its break (t4sp 0x5702C0)
        last = target;
        if ( last < 0 )
            last = piece.stages.size;
        for ( k = current; k < last; k++ )
            self waw_destructible_break( index, piece.stages[k], direction );
        self waw_destructible_set_model( index, target );
    }
    for ( i = 0; i < definition.pieces.size; i++ )
        if ( i != index && definition.pieces[i].parent == index )
        {
            transferred = int( amount * definition.pieces[i].parentpercent );
            if ( transferred != 0 )
                self waw_destructible_damage( i, transferred, type, direction, attacker );
        }
}

waw_destructible_break( index, stage, direction )
{
    origin = self waw_destructible_piece_origin( index );
    if ( isdefined( stage.effect ) )
        playfx( stage.effect, origin, anglestoforward( self.angles ), anglestoup( self.angles ) );
    if ( isdefined( stage.sound ) )
        waw_playsoundatposition( stage.sound, origin );
    foreach ( name in stage.spawn )
    {
        debris = spawn( "script_model", origin );
        debris.angles = self.angles;
        debris setmodel( waw_model_name( name ) );
        debris physicslaunch( origin, direction * 100 );
    }
}
