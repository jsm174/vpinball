// license:GPLv3+

#include "core/stdafx.h"
#include "mcp/McpInternal.h"
#include "core/SettingsService.h"
#include "ui/live/editor/SketchStore.h"

#include <sys/stat.h>

namespace VPX::MCP
{

const char* const GUIDE_TEXT = R"(Visual Pinball X MCP server. The tools act on the table session currently running inside VPX.
Coordinates are VPX units (1 inch = 47.06 units); x grows to the right, y grows toward the player, z is up (0 = playfield).
Tools: vpx_status (session, errors, log, this guide and its topics), vpx_table (open/new/save_as/get/set/audit), vpx_editor (open/close/playtest/stop/undo/save), vpx_part (list/get/set/add/delete/points/mesh/schema/transform/order),
vpx_geometry (vertices/at/near/gap/rampcheck), vpx_library (list/inspect/get_script/clone/import/export: complete assemblies with materials and script handlers from donor tables such as the VPX example tables, and, when a parts library is in the editor's Part Library folders (for instance the Blender pinball parts library converted to part packs: about 430 real pinball parts as ready made models, in the folders Posts, Screws, Flipper, Lane Guides, Bumpers, Switches, Bulbs, Inserts, Kickers and Miscellaneous), its part packs; vpx_library list shows what is there, import places one),
vpx_script (get/set/replace/append/export, run/eval in the live script), vpx_play (play/pause/step N ms), vpx_ball (list/create/set/destroy), vpx_sim (shot/plunge/flip/trace/sweep/stuckscan/autoplay/scenario with trajectories and script events; background:true runs it as a vpx_job, polled with vpx_job list/get/cancel), vpx_input, vpx_screenshot, vpx_export (pack the table and its companion files as a .vpxz for the mobile apps),
vpx_material, vpx_image, vpx_sound, vpx_collection, vpx_bookmarks (moments the user marked with F8 while playing because something felt wrong: look at the screenshot, get the measured path and hits, replay it in the simulator, then suggest or propose a fix), vpx_heatmap (where the ball went and hit things in your sim runs, with the parts near the hot cells and dead bands), vpx_reference (reference images to trace: flashers set up as editor only images, hidden in play, saved with the table; list / add / set / remove, seen in the 3D views, the blueprint and vpx_screenshot), vpx_locks (the parts the user locked: you can not change them, check before planning edits; a locked part may still be the subject of a vpx_proposal), vpx_proposal (suggest changes as named proposals the user sees as ghosts on the table and accepts or rejects, e.g. to compare options; poll list for the decision), vpx_changes (what the user and you edited in the editor, list since <seq>: check it before building on parts the user may have touched; vpx_status reports changeSeq), vpx_notes (the user's sketch marks on the playfield and their requests: when the user says to handle their requests or marks, vpx_notes list request:true status:open, then do what each asks and vpx_notes done; vpx_screenshot shows the marks).
Detailed notes per topic: vpx_status guide:"<topic>" with topic parts, geometry, sim, screenshot, library, table, script, export, vr, flexdmd, webview (Chromium pages on flashers and windows) or collab (working with the user: sketch marks, requests, locks, proposals, change log, heatmap, bookmarks). Read a topic before the first use of its tool.
When VPX was started without a table it shows its frontend (vpx_status playMode: Frontend) and no table is loaded: vpx_table open path:<table> or vpx_table new starts an editing session (vpx_table catalog lists the user's tables; open mode:"play" starts a play session instead), the other table tools are refused until then, and vpx_table close comes back to the frontend.
Building flow: vpx_editor open (or launch VPX with -LiveEdit), vpx_library clone or vpx_part add, vpx_script to wire logic, vpx_editor playtest, vpx_sim plunge/shot, vpx_editor stop, repeat, vpx_editor save.
Bare parts from vpx_part add have no materials: prefer vpx_library clone from a donor table.
Assets: vpx_image add <file> returns the image name to put in a part's image field; vpx_material list/add, vpx_sound list/add, vpx_probe for the reflection and refraction planes primitives name. get on an image or material reports usedBy, and unused lists the assets nothing refers to: check before deleting one. vpx_image reencode and vpx_sound reencode shrink one stored file the way the audit does (WebP or EXR, Ogg Opus, mono for a stereo playfield sound); vpx_table audit fix: "all" does it for the whole table. Parts are edited through their stored fields (vpx_part schema <type> lists them).
A flat textured disc, post or plastic is vpx_part add Primitive then vpx_part mesh shape:disc (the image covers the top face); meshes from .obj/.glb files load the same way.
Save often with vpx_editor save: vpx_status shows mcpEditsSinceSave, and a VPX crash loses everything since the last save.
Game time only advances while the table is playing; vpx_play with ms runs exactly that much game time then pauses. The game keeps running when the VPX window loses focus.
Conventions:
- Units: VPX units (50 units = 1.0625 inch, a standard ball has radius 25 and diameter 50); heights are above the playfield (z up); angles in degrees.
- 2D angles (flipper start_angle/end_angle, kicker orientation and Kick angle, gate and spinner rotation, trigger and decal rotation, hit target rot_z, primitive prim_rot1_z) turn clockwise seen from above; for directions 0 points up the table (toward the backglass, -y), 90 to the right (+x).
- Colors are integers 0x00BBGGRR (red in the low byte): pure red is 255, pure blue is 16711680.
- Primitive rotations: prim_rot1_x/y/z are the script's RotX/RotY/RotZ, prim_rot2_x/y/z the script's ObjRotX/ObjRotY/ObjRotZ, prim_trans_x/y/z the TransX/TransY/TransZ offset applied before RotX/Y/Z (so it orbits around position); size multiplies the mesh.
- Walls: is_bottom_solid makes the bottom face collide too, so a wall above the playfield acts as a ceiling (keeps a ball on an upper deck).
- Ramps: height goes linearly from height_bottom at the first point to height_top at the last one, along the path (vpx_part points reports calcHeight per point); wire ramp types sit at that height with their wires above it.
- vpx_part schema type:<Type> lists each stored field with its meaning, units, values (integer coded fields) and range where known. Writes refuse values an integer coded field does not know, clamp a value outside an enforced range like VPX does, and note values outside the usual range (valueNotes in the result).
- Where a part ends up: vpx_part get reports bounds (world box after every transform, z up); vpx_geometry vertices returns a part's transformed vertices (or writes them as .obj), so positions and rotation directions never need to be worked out by hand.
If vpx_status server.toolsFingerprint differs from the suffix of the server version seen at connect, or a documented parameter is refused, the client's tool list is stale: ask the user to reconnect the MCP client.)";

const std::map<string, const char*>& GuideTopics()
{
   static const std::map<string, const char*> topics = {
      { "parts", R"(vpx_part reads and writes parts through their stored definition: every field the table file keeps, named as in the VPZ packs (center {x,y}, height_top, material, image, visible, part_group, ui_locked...), nothing is gated by the script interface.
list: optional type filter (Flipper, Wall, Ramp, Light, Kicker, Bumper, Primitive, PartGroup...); the order is the drawing order.
get: the definition of a part (fields: [...] for a subset), its bounds (world axis aligned box {min, max, size} in table coordinates, z up, after every transform, from the mesh, outline or collision shape, see from) and for primitives their mesh (vertices, triangles, meshFile or builtin + sides), for flashers flasher: {triangles, winding} (0 triangles = nothing is drawn), and collections: the script collections the part belongs to (the Collections tab of the editor's properties pane; vpx_collection edits them). The materials, images, render probes, sounds and fonts a part uses are the name fields of its definition.
links: the sources a link field can name right now, with the exact link text: displays (a Flasher's image_src_link in render_mode 1 DMD or 2 display), segmentDisplays (render_mode 3) and states (lamps, GI strings, solenoids of a running controller, for the state links of flashers and lights; filter narrows them, max raises the 100 returned). kind limits it to display, segments or state. Sources exist only while their plugin is loaded and its game runs: ask during a playtest.
visible: name: why a part shows or not: its visible flag, its group with the play modes it shows in and whether that includes the current one, bounds, the rect it covers in the player camera's frame with onScreen full | partial | off and the cropping edges, and for a Flasher the triangles it draws, colour/alpha/intensity that skip it, its lightmap or state link, which way it faces, and per render mode whether the display link resolves and has a frame (display, DMD, segments) or a renderer is registered for its window (ancillary render). reasons lists what likely hides it. Display sources only exist while a game runs: ask again during a playtest.
Flasher points must run counter-clockwise seen from above: top-left, bottom-left, bottom-right, top-right. Clockwise points only draw through a fallback triangulation that can fill a concave outline wrongly (flasher.note in get says so); add and points reverse them for you (windingFixed, fixWinding:false keeps them as given).
set: data: {field: value} is merged into the definition (objects merge field by field, so size: {x: 60} keeps y and z) and the part is reloaded in place with meshes, physics and render state rebuilt. Script-style names are mapped when only case and underscores differ (HeightTop -> height_top, reported in mapped); unknown names are refused with suggestions before anything changes. Undoable.
add: type, x, y, optional name, data and points; type PartGroup creates a group at the root (data: {part_group: "Parent"} nests it; its space_reference starts as 0, inherit); centerline (points) + thickness generates the band outline of a Wall, guide or rim; circle (radius) + segments a round outline centered at x,y for a Light insert, Trigger, Wall post or Flasher. Reports overlaps: the solid parts whose collision shape the new part intersects. Bare added parts have no materials: prefer vpx_library clone for complete assemblies.
delete: names; a non-empty group needs withChildren:true; the playfield mesh needs force:true; balls are destroyed with vpx_ball; notDeleted lists the refused ones with the reason.
points: reads or replaces (points: [{x, y, z?, smooth?, slingshot?}]) the drag points of a Wall, Ramp, Rubber, Light, Trigger or Flasher; ramps go from the first point (bottom) to the last (top); calcHeight is reported per point.
points with bevel: {width, steps, points} cuts the corners back by width along both edges (the editor's Bevel, Ctrl+B): steps 1 is a flat cut, more a round fillet of that many segments (smallestRadius is reported, keep it above half a ramp's width); smooth points and the ends of an open ramp are left alone. points with arc: {bulge, segments, points} turns straight edges into circular arcs through their two end points (the editor's Arc): bulge is how far the middle of the edge moves, positive outward on a closed outline and to the right of the direction of a ramp, limited to a half circle; an edge is turned when both its end points are listed. points in both are 0-based drag point indices, default all. A round wall or post is add with circle (radius) and segments. Each is one undo step.
mesh: gives a Primitive a real mesh. shape disc | cylinder | box with radius, height, width, depth, segments in VPX units (z up, bottom at the part's position z, top face mapped to the whole image, size reset to 1,1,1): the built-in shape's cap UVs only cover a quarter of the image, so use this for discs, posts, plastics and targets. Or path to a .obj (units vpx, the default, z up; or meters: Blender's meters, +Y up) or a .glb (meters, +Y up).
schema: type: every stored field of a part type with its JSON type, its default (or an example from this table) and its meaning, enum values and units where known. Call it before setting fields of a type for the first time.
transform: dx, dy move; rotate (degrees), scale (or scaleX/scaleY), flipX, flipY act about the part's center: drag point parts fully, others through their rotation and size fields (reported in done/skipped).
order: moves the named parts to the end of the drawing order, in the given order: the last one is drawn last, over the others (decals, flashers and transparent parts depend on it).
add, delete, mesh and points need the editor open; set, add, delete, points, mesh, transform and order are undoable (vpx_editor undo). Edits during a playtest only reach the playtest copy (a warning says so). Images, materials and sounds are referenced by name: vpx_image add imports a file and returns its name. Asset, collection, script and table property edits made while the editor is open are undoable too.)" },
      { "geometry", R"(vpx_geometry queries the collision shapes (what the ball actually collides with) and the visible meshes of the running table.
vertices: name: the world mesh vertices of a part. A primitive after its full transform (size, prim_trans, prim_rot1 Z then Y then X, prim_rot2 Z then Y then X, position); ramps (incl. wire ramps), rubbers, walls, flippers, bumpers, gates, spinners, targets, kickers and triggers as VPX builds their visible mesh; all with the room placement for parts in a room space group. Up to max (default 500) evenly sampled vertices, or path writes the whole transformed mesh as a .obj. Lights, flashers, decals and text boxes have no mesh export: vpx_part get reports their bounds.
at: x, y (z default 25, a resting ball's center): the parts whose collision shape a ball centered there touches.
near: x, y, radius (default 150): the parts within radius with their distance, the closest point and gapForBall (distance minus a standard ball radius of 25: a ball centered at the point touches parts with gapForBall <= 0). Volumes (trigger and kicker capture zones) are flagged.
gap: names: [a, b]: the closest distance between two parts' collision shapes (sampled, about 1 unit precision), with the points it is measured between; a standard ball needs 50 to pass, less than that traps or blocks it.
Gates under the 10.9 physics profile collide through the wire or plate itself as it swings: at, near and gap measure it hanging at rest from its axis, not the zone it sweeps.
rampcheck: names (ramp or group names, default every ramp), joinDistance (default 20). Wire ramps collide as flat walls at the collision width (wire_distance_x + 20), the drawn wires sit at wire_distance_x. joins: an end of one ramp close to an end of another (gap, lateral offset, height step, direction change, a narrower ramp whose edge sticks into the wider one's path, visible wire ends that do not line up). surfaceEnds: ramp ends that meet no other ramp, with the surface found by probing down just past the end (playfield, wall top, primitive) and the height step there. pathClearance: a ball swept along every ramp (on the centerline and against each wall) that intersects another part's collision shape (an arch or guide wall running through the ramp mouth, a deck edge the ramp reaches too low, a post, another ramp's walls): the part, the penetration and where. underside: stretches where the ramp floor runs 28 to 52 above the surface beside it with nothing under the edge, so a ball rolling against the edge wedges under the ramp (add an invisible skirt wall there). wiresInBallPath: a visible wire of one ramp within a ball's reach while it rides another (clearance < 0: drawn through the ball). wireCrossings: wires of two ramps touching or crossing. warnings sums them up. Only ballPath ramps (collidable, playfield space, not a single wire guide rail) count as paths.)" },
      { "sim", R"(vpx_sim runs the physics in game time (deterministic, independent of the frame rate) and reports trajectories (samples every sampleMs), maxHeight, the end state, the script events fired (Hit, Unhit, Slingshot, Spin, Dropped, Raised, EOS, BOS), what the ball rode and touched, script errors and WARN/ERROR log lines. The table is paused afterwards. ms is game time to simulate (default 3000, max 60000).
shot: create a ball at x, y (z default 0) with vx, vy, or aimed at targetX, targetY with speed (default 30), run ms, destroy it unless keepBall:true (then its ballId can be traced further); reports whether it drained, settled or ended in a kicker (outcome, state, lastKicker, touching). Balls created by shot, flip or vpx_ball bypass the table's own ball release, so a table script that counts its balls (trough, BallsOnPlayfield...) does not know them: to test game rules, plunge or move the game's own ball (vpx_ball set).
plunge: real game flow: optionally press Start (startGame), pull the plunger (pull 0..1, default 1) for holdMs (default 400), release, trace every ball for ms. pullAtRelease reports how far each plunger had actually been pulled (its speed_pull sets how fast it pulls back).
flip: a flipper shot. Take the first ball, ballId, or create one at x, y (vx, vy); press the flipper (side left/right, default from the ball position) when triggered: flipWhenAlong (0 = flipper base, 1 = tip, the ball rolling down onto the flipper), flipAtMs after the start, or when the ball crosses flipWhenX / flipWhenY; preHold:true holds the flipper up first (cradle) and drops it for dropMs (default 150) before flipping; the flipper stays pressed holdMs (default 300). Reports atFlip (ball position, along, flipper angle), exit (speed and angle once the ball left the flipper: 0 = straight up, negative = left) and hitAfterFlip. Sweep flipWhenAlong to map release point to shot.
trace: run up to ms and trace every ball, stopping early on an until condition: {y: 1600} (a ball reaches y >= value, i.e. comes down to the flippers), {yBelow: 500} (reaches the top), {x}, {xBelow}, {speedBelow: 0.5, settleMs: 300} (ball settled, cradled or stuck), {event: "Bumper1" or "Drain Hit"}, {ballLost: true}, {approachingFlipper: true} (a ball is coming down onto a flipper; approach gives the flipper, side, ball and its position along the flipper); ballId restricts the checks to one ball; minMs (default 50) before any check. stoppedBy says what stopped it (timeout otherwise). The turn-based play loop: trace until approachingFlipper, flip that side with flipWhenAlong, trace again.
sweep: run a shot, flip or plunge once per value of a parameter: over (a name such as flipWhenAlong, flipAtMs, speed, pull, x) and values: [...]; or over: ["x", "y"] with values: [[...], [...]] for every combination, or with points: [[x1, y1], [x2, y2], ...] for those pairs only; base holds the run's arguments including its action. Each run is summarized: outcome, maxHeight, topY, exit, atFlip, hits, rode, crossed, goal, end. Up to 400 runs. The shot map a table author wants.
stuckscan: drop resting balls on a grid (area {left, top, right, bottom}, step default 60, z: 25 for the playfield or deck height + 25) in batches (maxBalls, default 20, fewer if the table script can not handle many balls), run ms (default 3000) per batch in real time, and report every spot where balls came to rest outside kickers and the plunger lane with the parts holding them: the traps. Balls the script released meanwhile are removed.
autoplay: a soak test bot for ms of game time (default 60000, up to 9 minutes, in real time): flips when a ball comes down onto a flipper, plunges, presses Start, nudges balls resting for 3 s; reports balls lost, average ball time, stuck episodes, script errors, switches that never fired and event counts per part. seed picks the random release points.
Every run tracks the ball each frame: rode lists the surfaces it rolled on in order ({on: part or playfield, t, x, y, z} at each change, so a ramp shows up even though ramps fire no Hit and the last entry says where it came back down), contacts every part it touched, impacts where it lost speed (a loss of at least 4 and a fifth of the speed within one frame, attributed to the part touched then, else the nearest collider: {part, t, x, y, z, speedIn, speedOut, loss}, the 10 largest, impactCount the total; sweeps summarize the hardest one per run): a ball that arrives slow or clunks shows which corner, wall end or edge took the energy. goal: "RightInlane" reports made or missed (an event of that part, or the ball touched it; ramps need the ball to ride them; sweeps add goalRate). crossAt: {y: 1000} or {x: 500} reports where the ball crossed that line (interpolated per frame, with speed and angle; sweeps get a crossed column). isolate: true (shot, flip, and sweeps of them) destroys every other ball first (except ballId) and the leftovers after, for repeatable runs; balls of the game removed this way are reported, the table script may still count them.
scenario: a regression suite for a table, run again after each change. path: a .json file (relative to the table folder) or scenario: the same object inline; only: [run names] for a subset; save: write the results to a .json file. Format: {"name": "Main shots", "defaults": {args merged into every run, e.g. "ms": 4000, "isolate": true}, "runs": [{"name": "left orbit", "args": {"action": "shot", "x": 120, "y": 1700, "targetX": 150, "targetY": 300, "goal": "LeftOrbit"}, "expect": {"goal": true}}, {"name": "spinner", "args": {"action": "sweep", "over": "vx", "values": [-2, -1, 0, 1, 2], "base": {"action": "shot", "x": 450, "y": 1500, "vy": -30}, "goal": "Spinner1"}, "expect": {"goalRate": 80}}]}. The run arguments may also sit directly in the run instead of args. expect: goal (true/false), outcome (prefix of the outcome text, or a list: "drained", "captured", "captured by Kicker1", "on the table"), fired ["Part" or "Part.Event"], notFired, rode [parts], maxHeight {min, max}, scriptErrors (most allowed, default 0, always checked); a sweep checks goalRate (least percent) and scriptErrors. The result lists each run with passed, the failed checks and a summary.
record: true (or a file name, default shots.json, relative to the table folder) on a shot, plunge, flip or sweep adds the run to the scenario file after it ran, with what it gave as its expectation (goal made or missed, outcome drained/captured, the last surface rode, a sweep's goalRate rounded down); name picks the run's name (an existing run of that name is replaced). Record the shots as they are tuned, then vpx_sim scenario path:"shots.json" after every change checks none of them broke; tighten the expect values in the file by hand.
background: true on any vpx_sim call returns a job id at once; vpx_job get id:<job> (waitMs to block) returns the progress, then the call's own result. Use it for sweeps, scenarios, stuckscans and autoplay that may outlast the client's request timeout.)" },
      { "screenshot", R"(vpx_screenshot captures the playfield window (the play view, or the editor view when the editor is open) downscaled to maxSize pixels (default 1280), as jpg (default) or png. path also writes the image to that file (the user does not see tool images: save the ones they should look at into a folder and tell them where); turntable views get -1, -2... appended to the name.
uiPage (e.g. homepage, settings/mcp, table/options) opens that in-game UI page for the capture and closes it afterwards.
view:'top' (editor open or playtesting) renders the whole playfield from above, orthographic, without the editor panels, cropped to the table: textured (shade:'wireframe' for outlines only), with the collision shapes outlined in red (colliders, default true), part names (labels, default true) and the ball paths of the last vpx_sim run with their hit points (trajectory, default true). The previous editor view is restored afterwards.
view:'blueprint' draws the editor's 2D schematic instead of a render: every stored part's top view shape in the win32 editor style (fills, outlines, drag points of the selected parts), the grid and the playfield image under the parts (grid and backdrop default to the table's own settings, shade:'wireframe' draws outlines only), with the same labels and trajectory overlays (colliders default to false there: the schematic already outlines every part). It shows parts that have no mesh or are invisible, so prefer it to reason about layout; use view:'top' to see the textured render.
region {left, top, right, bottom} (table units) frames and crops a top view or blueprint on that part of the table, e.g. a flipper area or a ramp join, at the full capture resolution. zoom (display px per table unit) with center [x, y] frames a blueprint around a point instead (not cropped).
target:'dmd' returns the current frame of the table's display (FlexDMD, PinMAME, script DMD...) at its native resolution scaled up, independent of where it is drawn; link picks another display source than the default DMD/CRT.
mode previews another play mode: the part groups visible in that mode (desktop, fss, cabinet, vr, mr) and, for desktop/fss/cabinet, that mode's view setup (camera, backdrop). The static prepass is disabled for the capture so the override shows at once.
camera {eye:[x,y,z], target:[x,y,z]} (table units, z up, editor open or playtesting) renders a perspective view from eye toward target, e.g. a standing player in front of the cabinet: eye [table center x, table bottom + 900, 1100]. mode 'vr' or 'mr' without camera uses that default player viewpoint.
turntable {center:[x,y,z] (default the table center), radius, height, count (default 4, up to 12), startAngle (degrees, 0 = from the player side)} returns count camera views evenly spaced around the center, one image each (maxSize default 640), e.g. to show a model from all sides. Mode and camera are restored afterwards.
crop zooms on a piece of any capture at the full capture resolution (then scaled to maxSize): {x, y, w, h} as fractions 0..1 of the frame with x,y the top-left corner, or {part: name, margin} for the area that part covers in the play view (the rect vpx_part visible reports). It is the way to look closely at something in a session started with -Play, where top view, blueprint and camera are not available; {part} follows the player camera, so use it on a plain capture, not with view or camera.)" },
      { "library", R"(vpx_library works with VPZ part packs and donor tables.
list: the .vpz part packs of the library folders (the editor's Part Library folders: the assets/library folder of the install and the ones in the PartLibraryFolders setting, such as a parts library kept in the preferences folder) (plus an optional folder path) and the donor tables: the ones bundled with VPX (exampleTable.vpz is a complete game to clone working assemblies from; blankTable.vpz the new table template; strippedTable.vpz a minimal table; lightSeqTable.vpz a light sequencer demo) and the tables in those folders (.vpx files, .vpz table packs: a pack with a table.json, as a folder or a zip).
inspect: a .vpz part pack (parts, asset counts) or a donor table (parts by type with positions, asset counts, script size; type filter).
get_script: reads a donor table's script like vpx_script get (sub, pattern, context, subs, startLine, endLine) without loading it as the session table.
clone: named parts of a donor table into the edited table with their materials, images and sounds, plus their script event handlers (Sub <Part>_<Event>) and the helper Subs and Functions those call, unless withScript:false; optionally centered at x, y. Handlers are only copied when the parts kept their donor names (conflicting names are renamed: adapt them with get_script and vpx_script append). Colliding material and image names are renamed on import.
import: a .vpz part pack (optionally centered at x, y). The pinball parts library is one pack per real part, named after it (Post - Plastic - Mini - Red, Screw #10-32 - Flat Head with washer, Lane Guide - 3_1_8...): each imports as primitives with a flat material per material of the model (several primitives named <part> - <material> when it has more than one), not collidable and marked as toys, in real size. Use them for the look of a part; the collision comes from VPX parts (a Wall post, a Rubber, a Flipper) placed with them. The models are CC BY-SA 4.0 (LICENSE.md and README.md in the library folder). export: named parts of the edited table to a .vpz part pack (path).
group: put the imported or cloned parts into this group (created if missing) instead of the pack's own root groups, so importing twice does not pile up numbered groups.
onConflict (import, clone): rename, the default, brings in an asset whose name is already used by a different one under a new name (identical assets are shared); existing makes the imported parts use the table's asset of that name.
import, clone and export need the editor open; an import or clone undoes as one record, copied script handlers included (vpx_editor undo).
Pack layout (a folder or a zip): manifest.json, table.json, parts/<name>.json with the stored fields (the same names as vpx_part get), images/<file> plus <name>.json (md5, alpha test...), sounds/, fonts/, meshes/<name>.glb (meters, +Y up, converted to VPX units on load; the primitive's size field then multiplies the mesh).)" },
      { "table", R"(vpx_editor drives the live editor: open it on the current table, close it back to play, playtest the edited table (a play session on a copy: part, table and script edits made during the playtest only reach that copy, the tools warn about it), stop the playtest, undo the last edit, save the table to its file. playtest and stop return once the switch is done, with the new status. playtest first writes <table>.before-playtest.vpx next to the table (backup:false skips it): VPX can crash while a playtest runs or stops, and that copy holds every unsaved edit; open it with vpx_table open, then vpx_table save_as the real name.
playtest tweak:true is the editor's Tweak Edit (F7): the playtest starts with the editor open on the running copy, to inspect and tweak the live state while the game runs (the same state as playtest followed by vpx_editor open). playtest cabinet:true is the editor's Play (Cabinet): the same playtest, shown with the table's cabinet (fullscreen) view instead of the desktop one, to check the cabinet point of view without changing the table. playtest vr:true is the editor's Play (VR) (Shift+F5, the goggles button): the playtest copy runs in the headset. VR can not be switched on a running session, so VPX ends the session and starts a new one for the playtest (the editor session is kept aside), and does the same again when the playtest stops, by vpx_editor stop or when the headset is taken off or the runtime exits; plugins are reloaded each time. It needs an OpenXR runtime and a connected headset: the editor probes for one in the background and disables Play (VR) without it, and the tool then fails with "No VR headset detected" and leaves the editor session untouched (the first call can wait a few seconds for the probe). If the headset goes away between the probe and the start, the playtest runs on the desktop: the result then has vr: false and a vrWarning. vpx_status reports vr.
vpx_table checkpoint name:"before-corner-cleanup" writes a copy of the edited table to <folder>/<table>.checkpoints/<name>.vpx without touching the table's own file (default name: a timestamp); checkpoints lists them; restore name:... reloads that copy as the current table (the session is replaced like open, the editor reopened if it was open), keeping the table's file name and marked unsaved, so vpx_editor save writes it over the table file. Take one before an experiment that may have to be undone wholesale.
vpx_table camera reads and edits the table's three points of view (desktop, cabinet, fss; active is the one this session renders): fov, look_at, x / y / z of the viewer, view_x_offset / view_y_offset (frustum shift: moves the picture without moving the viewer), rotation, scale_x/y/z, layback and mode (0 legacy, 1 camera, 2 window, with window_top_z / window_bottom_z). Without data it lists them with the meaning of each field; view + data edits one, live and undoable. When something standing above the back of the playfield is cut off (vpx_part visible says cropped: top), raise view_y_offset or pull the viewer back (y, z) and check with vpx_screenshot. importIni / exportIni load or write the views from the table's settings file, like the editor's camera Import and Export.
vpx_table catalog lists the tables of the user's table folders (the ones VPX's frontend browses, the Frontend.TableFolders setting; path adds a folder), each with its title and the path to open; filter narrows them by title or path. Use it when the user names a table instead of giving a file.
vpx_table open (path) or new (template: blank, the default, with playfield, flippers, cabinet and lighting; stripped: no parts at all; example: the full example game; lightseq: the light sequence demo) replace the running session with an editing session on the new table and return once it is up, with its status; both are refused while the current table has unsaved changes, unless discard:true gives them up; save_as (path) saves under a new name: a .vpx path writes a table file, a .vpz path a zip pack, an existing folder a folder pack. The table only takes the new name once the file is written: a failed save_as leaves it on its previous file. Saving a folder pack updates the folder in place, file by file: the table's own files are written or removed, any other file of the folder is left alone. When some files could not be written the save fails with fileFailures and completeCopy, the folder that holds the whole saved pack. Files of the folder that are not the table's own (a .blend, notes, exports) come back as unclassifiedFiles after a save: vpx_table pack_files lists them with the ones already marked, and data: {"<file>": "kept" | "deletable"} marks them (kept: preserved and copied along on save_as; deletable: removed by the next save; unmarked files are never touched). When VPX was started in its frontend (vpx_status playMode Frontend at launch): open mode:"play" launches the table as a play session instead of opening the editor, and vpx_table close ends the current table session and returns to the frontend (refused with unsaved changes unless discard:true; when VPX was started on a table there is no frontend to return to and close is refused).
vpx_table get lists the table level properties with their meaning (width and length of the playfield, color_grade_image, fss_enabled, playfield_image_in_editor, playfield image and material, ball image, backdrop images and color, physics: profile (10.8 or 10.9 engine behavior), gravity, slope, friction, elasticity, scatter, nudge; lighting, environment, AO, SSR, bloom, tonemapper, exposure; glass heights; volumes); fields: [...] for a subset. set applies data: {field: value} live, undoable while the editor is open; during a playtest the edited table gets the change too, so it survives the playtest. Image and material names are checked. It also returns bundledFonts, the font files stored in the table; the font a Decal or TextBox uses is the font object of its definition.
vpx_table get / set also cover the table information of the editor's Table Info tab: table_name, author, version, release_date, author_email, author_website, blurb, description, rules (free text), screenshot (the name of a table image, used by frontends) and custom_info (an object of name/value strings; a set replaces all the pairs), and table_notes, the free text of its Table Notes tab. They are saved in the table file and undoable like the other table fields.
vpx_table physics_migration is the editor's Physics Profile Conversion 10.8 to 10.9 wizard (Tools menu). Without apply it only reports: flippers (inertiaRatio = shape inertia / rod inertia, and the Mass or Strength the conversion would write), rubbers bouncy enough for the wall friction compensation, gates whose bracket plates would hit the ball, findings to check by hand (parts and script lines, no automatic fix), the plan in words and what to retest. flipperMode picks the flipper conversion: legacy (default, Mass / k: swing and ball response as in 10.8), swing (Strength * k: 10.8 swing, ball response from the real flipper shape), none (full 10.9 flipper). apply:true converts and selects the 10.9 profile as one undo step; it is refused on a table already in 10.9. Setting physic_profile with vpx_table set changes the profile only and converts nothing.
vpx_table audit, with the editor open, also returns findings: what the editor's Audit & Fix dialog lists, each with an id, a severity, the part, image, sound, material or script line it is about, and for the ones VPX can repair the fix it offers (glass height, spherical mapping, negative light intensity, translucent opaque primitives, missing backdrop images, missing PinMAME timers, images not stored as WebP or EXR, sounds not stored as Ogg Opus or stereo on the playfield). fix: [ids] applies those fixes, fix: "all" every offered one; each is one undo step, and the ids change after a fix, so read them from the result. The image re-encode is lossless and only kept when the file gets smaller; a fix that would change nothing is listed under notFixed with the reason.
vpx_table audit runs the VPX table audit (script problems such as duplicate declarations or deprecated APIs, invalid glass, legacy ball mapping, data fixed on load, part inconsistencies) and returns errors, warnings and notes; tables with VR content (part groups limited to some play modes or placed in room space) also get a vr section: groups with the modes they show in and their space, the bounds of the room space parts, and warnings (VR-only groups never shown under forced VR without a headset, VR-visible parts outside the playfield).
Saving: vpx_editor save writes the table to its file through the editor (authored visibility, undo clean point); mcpEditsSinceSave in vpx_status counts the edits since. A <table>.vbs sidecar next to the table file replaces the embedded script on load: vpx_status and vpx_script report it.)" },
      { "script", R"(vpx_script works on the table script (the edited table's during a playtest).
get: the whole script, a line range (startLine, endLine), one Sub (sub), grep matches (pattern, context lines around each, default 2) or the Sub/Function index (subs:true).
set replaces the whole script (text, or path to a .vbs file); export writes it to a file (path); replace swaps find with replacement (all:true for every occurrence); append adds text at the end. Edits apply to the next play session (vpx_editor playtest), they are undoable while the editor is open (the whole script is snapshotted per edit), and they are refused during a playtest. The editor's script pane shows them at once.
check compiles the script the way the editor's Check syntax (F7) does: it is only parsed, no statement runs, and no game starts. Syntax errors come back with line, column, message and the source line, and are marked in the script pane. It needs the editor open and no playtest. What only fails when the code runs (an unknown name, a type mismatch, a missing part) does not show here: playtest and read vpx_status recentScriptErrors for those.
api name:<part, collection, part type or interface> lists what the script can do with it: properties with their type and read/write access, methods with their signature, and events with the handler to write (Sub Bumper1_Hit()). Use it before writing script code for a part type: the script names (Bumper1.Force) are not the stored field names of vpx_part.
outline lists the declarations of the table script as the editor's script outliner does: Subs, Functions, Classes with their members and Consts with their line and signature (kind filters, kind:"dim" lists the variables). symbol name:<name> finds one declaration, in the table script or in the builtin libraries (core.vbs and the files the script pulls in with GetTextFile): its signature, the comment above it and its line; for a class, or a variable bound with Set x = New C, its members. Use it to check how a core.vbs helper (vpmTimer, vpmNudge...) is declared before calling it.
run executes VBScript statements in the running script context and returns the script errors and WARN/ERROR log lines it caused; eval evaluates an expression and returns its value (e.g. Flipper1.X, Score, BallsOnPlayfield). Both need a running script (not in editor mode).
Script errors carry a sequence number (seq), the session they happened in, the failing line's text and whether the code was the table script or loaded at run time (ExecuteGlobal, a library .vbs): vpx_status recentScriptErrors and lastScriptErrorSeq, sim results scriptErrors (deduplicated by line and message).)" },
      { "export", R"(vpx_export packages the current table as a .vpxz archive for the mobile apps (iOS, Android): a zip holding one folder with the table and its companion files, the format their import and web server accept.
The table's folder is packed (the table, its .vbs sidecar, .ini settings, backglass, DMD/FlexDMD folders, pinmame, music...) except cache/ and any other table (.vpx file or .vpz pack): the mobile import expects exactly one table per archive, so other versions kept in the folder are left out and listed (otherTablesLeftOut). The table ini is included even when it lives elsewhere.
System files (.DS_Store, ._*, any dot file, Thumbs.db, desktop.ini) are skipped. exclude: ['art/', '*.psd'] leaves out files or folders by relative path or name (* and ? wildcards, a trailing / for folders). Authoring files (.psd, .blend, .xcf, .kra, .ai, .fbx, .zip...) are packed but listed under possibleSourceFiles.
The table file on disk is packed: save:true saves the table first, otherwise unsaved edits are reported and left out. dryRun:true lists what would be packed. path defaults to ~/Downloads/<table folder>.vpxz. The archive is written in the background, VPX keeps running. Copy it to the device (AirDrop, Files, the app's web server upload, adb push) and open it with VPinball: it imports as one table.)" },
      { "ramp", R"(vpx_ramp judges and tests the collision ramp a ball rides, with the rules that came out of a survey of every ramp in 172 real tables (2315 ball-path Ramp parts, 1598 raised ones ride tested in VPX, 2026-11-03).

plan (points, finish, width, walls, minRadius, grade): lays a route out. points are waypoints [[x, y, z?], ...] from where the ball comes on to where it leaves; a z is the floor height there (the ball's bottom; 0 at the entry when none is given) and the heights run linearly between the waypoints that carry one, so [entry 0] [top 120] [top 120] [exit 60] climbs, runs level and descends. Corners become arcs of minRadius (150; less when the segments are too short, the result says so), sampled every 6 degrees; exit:"spread" runs the ramp on level past the last waypoint by the distance a spread wireform exit needs before the ball drops through (exitExtension, about 58), so the collision ends where the wires have opened; the collision width is 60 for wire and 70 for a plastic, metal or clear sheet; walls 62. The result lists the drag points VPX stores (z offsets from the linear height_bottom to height_top run), the floor per point, each bend with its radius, each stretch with its effective grade and direction, the climb speed the entry needs (16.4 + 0.077 x effective height gained) and warnings; nothing is written.
apply (plan arguments and name): creates the invisible flat collision Ramp (editor open) and returns the fit of what was made, rampcheck findings included: a part cutting into the path where the route crosses it, an exit end above the playfield (a wireform exit needs the loop or a drop and an end stop), and the wedge gaps where a low floor runs over the playfield (skirt walls). The ball then needs the visual: vpx_wireform over it, or a sheet.
fit (name, names, rampcheck): per ramp the length, ends, the top (inside the ramp when it climbs then descends: then the ball travels from the first point to the last; otherwise it climbs from the low end and descends from the high one), effective drop (table tilt included: a point's effective height is z - y * tan(tilt), so a level ramp still rolls toward the player), effective slope, collision width, walls, tightest bend radius, the climb speed the low end needs, and one entry per rule with pass/warn/fail, the measured value and the share of descents that got through on real ramps at that value:
- collision width 55 to 60 for wire rails, about 70 under a plastic or metal sheet; never under 50 (40-50 wide: 13% through; 55-60: 91%).
- walls of 20 or more; 62 is the common value (no walls: 66%; 20-40: 93%).
- effective downhill grade of 4 degrees or more wherever the ball must keep rolling, and no 60 unit stretch that runs level or uphill in the descent direction (0-2 degrees: 64%, mostly stalls; 4-6: 86%).
- bend radius 150 or more where possible, never under 50 (under 50: 69%; 250-500: 93%).
- climb speed needed about 16.4 + 0.077 x effective height gained (survey median 23.7); a flipper shot gives 34 to 50, a full plunge 40 to 60: a ramp needing more than 40 is a warning, more than 50 a fail.
- rampcheck findings count as defects: another part cutting into the path (the commonest cause of a lost ball), a lip or drop where an end meets a surface, an open edge a ball wedges under, gates or kickers on the ramp (no findings: 92% through; 4 or more: 77%).

sheet (ramp or points, name, finish, floorWidth, wallHeight, thickness, wallSides, wallSpans, flap, material, image): the plastic, metal or clear sheet ramp drawn over a collision ramp, as a non collidable toy Primitive in table coordinates. From the survey's 1,000 sheet ramps: the visible floor is 74 wide (plastic), 69 (metal), 76 (clear) with 4 (plastic) or 2 (metal) of thickness, its top on the collision floor; the walls are 50 high (36 on opaque printed ramps) with a 6 fillet where they meet the floor on vacuum formed plastic and a 6 hem flange along the top on sheet metal; they can be left off per side (wallSides) or drawn only on spans ([{from, to, side}]); a 60 long steel flap lies from the low end onto the surface in front of it; handover runs the floor on without walls past the high end (30 is typical) under the first wires of the wireform that takes the ball, whose entry tabs hook over it. The collision stays 70 wide with walls 62 under it (the drawn walls sit just outside the collision walls). Materials Ramp Plastic, Ramp Metal (metal type) and Ramp Clear (opacity 0.55, active) are created when the table has none; image maps along the sheet (u along the route, v across the profile). Rebuild after changing the ramp's points.
test (name, descend, climb, speeds, ms): needs a playtest. Descents set a ball on the floor 25 units past the top rolling toward the exit at 3 and 15 (slow and fast). The climb rolls a ball in from 70 units before the entry on the surface it meets (only when that surface is within 12 of the floor), first at 60, then bisects between 6 and 60 in 5 rounds for minClimbSpeed. Verdicts: through (reached the far end), stalled (stopped on the ramp), rolled_back, fell_off (dropped 30 or more within 0.4 s after leaving the ramp away from its ends), left_side (rolled over the side onto something at about the same height), missed (never got on). A failed run carries a diagnosis: where along the ramp, the grade and bend there, the parts cutting in or open edges nearby, and the likely cause in the survey's order (part cutting in, too little grade, an end, low walls, wedge gap, tight bend). The result ends with the fit of the same ramp. Each run is a vpx_sim shot (impacts and rode included); background:true runs the whole test as a job.

Physics for a wireform: never make the wire mesh collidable (35% through in the survey against 91% for a 55-60 wide collision Ramp with walls); draw it with vpx_wireform over an invisible flat Ramp. Under a plastic or metal sheet the collision stays about 70 wide with walls 62 even when the drawn walls are 50.)" },
      { "wireform", R"(vpx_wireform builds the visible bent wire rail (habitrail) around the route a ball rides, shaped after the 360 wireform meshes measured on their collision ramps in the ~/tables survey (172 tables, 2026-11-03; medians: wire 6.5, floor pair 38 apart, guards 56 apart and 38 up, open top U hoops 65 wide every 85 to 95 hanging 12 below the floor wires, legs within 13 degrees of vertical) and after the exits traced along the wires (hairpin: a rounded tip 60 past the collision end; spread: the floor pair opens from 38 to 68 over 100 of wire so the ball falls through, then closes 180 past the end, level, the inlane feed).
Styles (layout): rail4 (default: floor pair, two guards, hoops every 95, vertical legs under every second hoop, spread or hairpin exit and the guards closed in their own U), rail3, rail2 (floor pair and hoops every 85), williams (Theatre of Magic: 33 / 67 / 28.5, stirrups every 300, diagonal struts, long hairpins), gottlieb (Tee'd Off: 50 x 54 box in closed rings). The floor wires sit floorLift above the route (about 4: where a resting ball touches the pair). exit picks what auto puts at the low end: auto (spread when that end is 40 or more above the playfield, else hairpin), spread, hairpin, none; the wires of a spread start opening spreadPullBack (about 58) before the collision end, where the gap passes the ball and it drops through: lay the collision ramp out with vpx_ramp plan exit:"spread", which runs it on level by the same distance. entry (rail styles) puts a tab at the other end: the floor wires hook down over the end of the ramp that hands the ball over, the guards stop 15 short; the sheet ramp's handover runs its floor on under them. legs end in a flat loop screwed to the surface; tunnels [{from, to, spacing}] put closed rings along a span. Physics stays on an invisible flat collision Ramp (width 55 to 60, walls 60 to 62, floor at the ball's bottom): pass it as ramp, its centerline and heights are the route; or give points [[x, y, z], ...] along the floor.
Layouts (offsets are [across, up] from the route): williams (default, Theatre of Magic): floor pair 33 apart, upper pair 67 apart and 28.5 up; gottlieb (Tee'd Off): floor and upper pairs 50 apart, 54 up, a box the ball sits deep in. wires 2 gives the floor pair only (Cactus Canyon guides, Cirqus Voltaire returns), 3 adds one raised rail (thirdRailSide), 4 the pair, 5 and 6 top wires. Wire diameter 6.3 (real meshes run 5 to 9).
Supports go every 6 to 8 inches (280 to 370 units), never every few inches: stirrups (williams) are the open hoop under the bundle, a half round bottom 12 below the floor wires and straight arms just inside the upper rails up to their height, 65 wide and 41 tall on the real rail; rings (gottlieb, drops, tunnels) are closed circles fitted around all the wires, with style open or flat for a cutout or a flat bottom; rungs are plain bars between the floor wires (Cactus Canyon: two on a 500 unit guide); cradles are VPE's deep bracket (fit vpe) or the lifted U (fit under), kept as options.
Legs: struts (williams) are one straight diagonal wire from the outside of an upper rail down to a flat 60 x 20 loop lying on the surface the probe finds (playfield, deck, groundZ), running back along the route 2.6 times the height (about 20 degrees); stands are the short vertical bracket with a U-hook foot (Cirqus Voltaire). Put one near each end and every 8 to 10 inches.
Ends (start, end; one or a list): hairpin joins two rails (rails, 1 based, default the floor pair) into a narrow U past the end, the exit where the ball rolls off: both pairs run on past the end and each closes in its own long narrow U, the floor pair with loopDiameter the floor spacing plus four wires and leadLength 130, the upper pair a little wider (its spacing plus a wire) and shorter (115); tilt dips them; loopDiameter below the rail spacing narrows the leads, above it flares them. drop bends the whole bundle a quarter turn down on bendRadius (default 141, 3 inches) and runs straight down dropLength with closed rings around the drop and a larger mouth ring, kept above the playfield. elbow bends two rails straight down into a hole, cutoffs stop the other rails short of it.
With no supports given the rail styles place hoops and legs as above; williams places stirrups every ~300, struts every ~450 and, when no end is given, the exit hairpin at the lower end of the route; gottlieb places closed rings every 260 and stands every 520. The ramp's first drag point is the route start; reverse:true flips it. A wireform never starts on the playfield (a plastic or metal ramp climbs first), bends have a radius of 3 inches or more, the rail stays 62 above any playfield the ball passes under, and the exit over an inlane sits about 64 high with an invisible low elasticity end stop wall in the physics. preview:true reports fixtures and dimensions without writing the mesh; the result lists every fixture with its table position, the bounds and the length in inches. Rebuild after every change to the ramp's points: the mesh does not follow the ramp by itself. Real wireforms to compare with are loaded as hidden primitives Ref_* in /Users/jmillard/test/wireform_demo/WireformDemo.vpx.)" },
      { "vr", R"(Play modes and VR: part groups choose the play modes they show in (desktop, fss, cabinet, vr, mr) and a space (space_reference 0 inherit from the parent group, 1 playfield, 2 room). The playfield space carries the whole table with its cabinet, scaled, raised and sloped to fit the player's setup; the room space is the real-world room, unscaled, for room decoration. A group's parts keep their place when vpx_part set changes its space_reference: their coordinates are re-expressed.
VPX uses the VR/MR visibility only when a headset is actually connected. RenderingModeOverride 2 (forced VR, e.g. on a phone) without a headset makes the script see RenderingMode 2, but parts are filtered and the camera set by the current view mode (desktop, FSS or cabinet): VR-only groups stay hidden and room space parts are drawn on the normal view.
vpx_screenshot mode:'vr' (or desktop/fss/cabinet) previews a mode, camera {eye, target} picks any viewpoint, turntable shows a model from all sides; vpx_table audit lists the VR groups, the room space parts and likely problems; vpx_part get reports each part's bounds to check what lies outside the playfield.)" },
      { "collab", R"(Working with the user in the live editor. The user draws on the playfield (sketch marks: green path, blue ramp, purple wireform, yellow target, orange hole, red problem) and asks questions at a spot or a part (right click, Ask Assistant): vpx_notes list request:true status:open lists what they asked, do each request, then vpx_notes done. A green path always means the ball rolls on the playfield: build it with guide walls, lane guides or rails, never as a ramp or wireform (those are the blue and purple marks), and a path that crosses itself or another stays on the playfield too. Your own marks (vpx_notes add) show in their editor and in your screenshots.
Before changing a part check vpx_locks (locked parts are refused, the user unlocks them). The editor lock of a part (ui_locked, common on stock and cloned parts) is refused as well until you unlock it with vpx_part set data:{ui_locked: false}. Also check vpx_changes since:<seq> (what the user edited by hand since you last looked; vpx_status reports changeSeq). To offer options instead of editing, vpx_proposal propose with the tool calls as ops: the user sees ghosts, accepts one undo step or rejects; poll vpx_proposal list for the decision. Proposals of one group are alternatives.
After vpx_sim runs, vpx_heatmap shows where the ball spent time, hit things or rested (dead bands) with the parts next to the hot cells; the user sees the same layer. vpx_reference adds reference images to trace (flat flashers the play modes do not render, also made by the user with Add Part > Reference Image). When the user presses F8 while playing, vpx_bookmarks holds the last 6 s with a screenshot: review the path, flips and hits, replay the first plunge or flip with the given vpx_sim args, then suggest or propose a fix.
Every sidecar (<table>.notes/locks/proposals/bookmarks.json) lives next to the table file and is left out of vpx_export.)" },
      { "flexdmd", R"(FlexDMD in VPX: the plugin needs Run = True to produce frames (Show is already True by default, False hides it). Images named "VPX.<image>" are read from the saved table file, so images added since the last save are missing: save first, or use image files on disk relative to ProjectFolder (vpx_image add warns when the script mentions FlexDMD).
To show it on the playfield, use a Flasher with render_mode 1 (DMD) and an empty image_src_link (the default DMD). vpx_screenshot target:"dmd" returns the current frame at native resolution.
A plugin call that fails (e.g. a FlexDMD object reporting an error) raises a script error, reported like any other (vpx_status recentScriptErrors, the errors of vpx_script run); other plugin messages (missing assets...) are in vpx_status recentLogErrors and in the warnings of sim results.)" },
      { "webview", R"(The WebView plugin (Chromium pages as table displays) from the table script. Screens are what VPX sees: WebView.Screen id, width, height creates a virtual canvas, read by a flasher as ctrl://webview/display?id=<id>. Pages are what Chromium renders: WebView.Open "name", "folder/index.html" (the url is relative to the table folder, vpx://table/; a query string such as ?hide&auto reaches the page), then WebView.Place "name", screen, x, y, width, height puts it on a screen in screen pixels. Give the screen the flasher's aspect ratio (a 946 x 180 flasher: a 1260 x 240 screen), a different shape is stretched.
Flasher setup that works: corners counter-clockwise seen from above (top-left, bottom-left, bottom-right, top-right; vpx_part add and points fix a clockwise order, vpx_part get reports flasher.triangles), then either render_mode 2 (display) with image_src_link "ctrl://webview/display?id=N", or render_mode 4 (ancillary window render) with render_style 1 backglass / 2 score view / 3 topper plus WebView.ShowScreen N, "backglass" (or "scoreview", "topper"). modulate_vs_add 0 is additive (black = off, the wall shows through), about 0.9 an opaque screen; alpha 100, color white.
A screen on the back wall: the cabinet back panel (SidesTop) stands at y = 0, 952 wide and 234 high, and the wood rail hides z 0 to 54. Stand the flasher just in front of it: points spanning the width at y about 0.5 plus and minus half the wanted height, rotation_x -90, height = the vertical center (points (6.3,-89.5) (6.3,90.5) (952.2,90.5) (952.2,-89.5), rotation_x -90, height 144 covers z 54 to 234). The desktop camera crops what stands much above the back edge of the playfield: vpx_part visible name:<flasher> reports the screen rect and what crops it, and whether the display link resolves and has a frame.
CEF starts once per process, while VPX unloads and reloads every plugin when the table session is replaced (vpx_table open, new, restore; playtests keep them loaded). A WebView plugin built before it pinned itself at load crashes VPX on the first page opened after such a switch (vpx_status lastCrashReport shows WebView::PrepareApplication): update the plugin, or restart VPX on the table. In a session launched with -Play, vpx_screenshot crop zooms on the screen.
Debugging a page: set WebView.EventHandler = "WebView_OnEvent" (Sub WebView_OnEvent(page, name, data)) and call WebView.Eval "name", "{ vpx.emit('info', document.title) }" (each Eval is its own global script: wrap it in { }); the page console goes to the VPX log prefixed with the page name (vpx_status logLines). Whether the plugin is enabled for the table or globally: vpx_table settings key:"Plugin.WebView.Enable".)" },
   };
   return topics;
}

static const char* const ITEM_TYPE_NAMES[] = { "Wall", "Flipper", "Timer", "Plunger", "Textbox", "Bumper", "Trigger", "Light", "Kicker", "Decal", "Gate", "Spinner", "Ramp", "Table",
   "LightCenter", "DragPoint", "Collection", "DispReel", "LightSeq", "Primitive", "Flasher", "Rubber", "HitTarget", "Ball", "PartGroup" };

const char* const ACTION_NAMES[] = { "LeftFlipper", "RightFlipper", "StagedLeftFlipper", "StagedRightFlipper", "LeftMagnaSave", "RightMagnaSave", "LaunchBall", "LeftNudge",
   "CenterNudge", "RightNudge", "Tilt", "AddCredit", "AddCredit2", "StartGame", "Lockbar", "Pause", "PerfOverlay", "OpenInGameUI", "ExitGame", "InGameUI", "VolumeDown", "VolumeUp",
   "VRRecenter", "VRUp", "VRDown" };

string ItemTypeName(ItemTypeEnum type)
{
   const size_t i = static_cast<size_t>(type);
   return i < std::size(ITEM_TYPE_NAMES) ? ITEM_TYPE_NAMES[i] : "Unknown"s;
}

ItemTypeEnum ItemTypeFromName(const string& name)
{
   for (size_t i = 0; i < std::size(ITEM_TYPE_NAMES); i++)
      if (StrCompareNoCase(name, ITEM_TYPE_NAMES[i]))
         return static_cast<ItemTypeEnum>(i);
   return eItemInvalid;
}

string EventName(int dispid)
{
   switch (dispid)
   {
   case DISPID_HitEvents_Hit: return "Hit"s;
   case DISPID_HitEvents_Unhit: return "Unhit"s;
   case DISPID_SurfaceEvents_Slingshot: return "Slingshot"s;
   case DISPID_FlipperEvents_Collide: return "Collide"s;
   case DISPID_SpinnerEvents_Spin: return "Spin"s;
   case DISPID_TargetEvents_Dropped: return "Dropped"s;
   case DISPID_TargetEvents_Raised: return "Raised"s;
   case DISPID_LimitEvents_EOS: return "EOS"s;
   case DISPID_LimitEvents_BOS: return "BOS"s;
   default: return ""s;
   }
}

ToolOutput TextOutput(const json& j) { return ToolOutput { j.dump(), ""s, ""s, false }; }

ToolOutput ErrorOutput(const string& msg) { return ToolOutput { msg, ""s, ""s, true }; }

ToolStep Immediate(std::function<ToolOutput()> fn)
{
   return [fn]() -> std::optional<ToolOutput> { return fn(); };
}

ToolStep WithPlayer(std::function<ToolOutput(Player&)> fn)
{
   return Immediate([fn]() { return g_pplayer ? fn(*g_pplayer) : ErrorOutput("No table session is running"s); });
}

static string VariantToString(VARIANT& v, json& out)
{
   switch (V_VT(&v))
   {
   case VT_EMPTY:
   case VT_NULL: out = nullptr; return ""s;
   case VT_BOOL: out = V_BOOL(&v) != VARIANT_FALSE; return ""s;
   case VT_I2: out = V_I2(&v); return ""s;
   case VT_I4: out = V_I4(&v); return ""s;
   case VT_UI4: out = V_UI4(&v); return ""s;
   case VT_R4: out = V_R4(&v); return ""s;
   case VT_R8: out = V_R8(&v); return ""s;
   case VT_BSTR: out = MakeString(V_BSTR(&v)); return ""s;
   case VT_DISPATCH: out = "[object]"s; return ""s;
   default: break;
   }
   VARIANT conv;
   VariantInit(&conv);
   if (SUCCEEDED(VariantChangeType(&conv, &v, 0, VT_BSTR)))
   {
      out = MakeString(V_BSTR(&conv));
      VariantClear(&conv);
      return ""s;
   }
   return "Unsupported variant type "s + std::to_string(V_VT(&v));
}

HRESULT GetDispProperty(IDispatch* disp, const string& name, json& out, string& error)
{
   wstring wname = MakeWString(name);
   LPOLESTR names[] = { const_cast<LPOLESTR>(wname.c_str()) };
   DISPID dispid;
   HRESULT hr = disp->GetIDsOfNames(IID_NULL, names, 1, LOCALE_USER_DEFAULT, &dispid);
   if (FAILED(hr))
   {
      error = "Unknown property '"s + name + '\'';
      return hr;
   }
   DISPPARAMS params = { nullptr, nullptr, 0, 0 };
   VARIANT result;
   VariantInit(&result);
   EXCEPINFO excep {};
   hr = disp->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &params, &result, &excep, nullptr);
   if (FAILED(hr))
   {
      error = "Failed to read '"s + name + "' (hr=" + std::to_string(hr) + ')';
      return hr;
   }
   error = VariantToString(result, out);
   VariantClear(&result);
   return error.empty() ? S_OK : E_FAIL;
}

IEditable* FindPart(Player& player, const string& name)
{
   for (IEditable* part : player.m_ptable->GetParts())
      if (StrCompareNoCase(part->GetName(), name))
         return part;
   return nullptr;
}

Ball* FindBall(Player& player, int id)
{
   for (Ball* ball : player.m_vball)
   {
      int ballId;
      if (SUCCEEDED(ball->get_ID(&ballId)) && ballId == id)
         return ball;
   }
   return nullptr;
}

json BallJson(Ball* ball)
{
   int id = -1;
   ball->get_ID(&id);
   const vec3& p = ball->GetPosition();
   const vec3& v = ball->GetVelocity();
   return json { { "id", id }, { "x", Round(p.x) }, { "y", Round(p.y) }, { "z", Round(p.z) }, { "vx", Round(v.x, 2) }, { "vy", Round(v.y, 2) }, { "vz", Round(v.z, 2) }, { "radius", Round(ball->GetRadius()) } };
}

json EventsJson(const std::vector<CapturedEvent>& events, uint32_t startMs)
{
   json arr = json::array();
   for (const CapturedEvent& e : events)
   {
      json j { { "t", e.gameTimeMs - startMs }, { "part", e.part }, { "event", e.event } };
      if (e.ballId >= 0)
         j["ball"] = e.ballId;
      arr.push_back(j);
   }
   return arr;
}

// Keeps the events of one ball (and the ones without a ball, like timers) in a sim result, counting the others
void FocusEvents(json& result, int ballId)
{
   json mine = json::array();
   int others = 0;
   for (const json& e : result["events"])
   {
      if (!e.contains("ball") || e["ball"].get<int>() == ballId)
         mine.push_back(e);
      else
         others++;
   }
   result["events"] = mine;
   result["otherBallEvents"] = others;
}

// Summarizes a run for one ball: stayed on the table, drained, or captured by a kicker; a ball destroyed by the script right after a kicker hit counts as captured by it
void AddOutcome(json& result, Player& p, Ball* ball)
{
   string lastKicker;
   for (const json& e : result["events"])
      if (e["event"] == "Hit")
         if (IEditable* part = FindPart(p, e["part"].get<string>()); part && part->GetItemType() == eItemKicker)
            lastKicker = part->GetName();
   if (ball)
   {
      const vec3& pos = ball->GetPosition();
      const bool drained = pos.y > p.m_ptable->m_bottom;
      result["drained"] = drained;
      const vec3& vel = ball->GetVelocity();
      const float speed = sqrtf(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
      const bool inKicker = ball->m_hitBall.m_d.m_lockedInKicker;
      const string state = drained ? "drained"s : inKicker ? "in kicker"s : speed < 0.5f ? "settled"s : "moving"s;
      result["state"] = state;
      result["outcome"] = drained ? "drained"s : inKicker ? ("captured by "s + lastKicker) : ("on the table, "s + state);
      if (!drained)
      {
         json touching = json::array();
         for (const PartDistance& d : PartsNear(p, Vertex3Ds(pos.x, pos.y, pos.z), ball->GetRadius() + 2.f))
            if (!d.volume)
               touching.push_back(d.part->GetName());
         result["touching"] = touching;
      }
   }
   else
   {
      const bool drainLike = !lastKicker.empty() && (lowerCase(lastKicker).find("drain") != string::npos || lowerCase(lastKicker).find("outhole") != string::npos);
      result["ballDestroyedByScript"] = true;
      result["drained"] = drainLike;
      result["outcome"] = lastKicker.empty() ? "destroyed by the script"s : (drainLike ? "drained ("s + lastKicker + ')' : "captured by "s + lastKicker + " and destroyed by the script");
   }
   if (!lastKicker.empty())
      result["lastKicker"] = lastKicker;
}

int ActionIndex(const string& name)
{
   for (size_t i = 0; i < std::size(ACTION_NAMES); i++)
      if (StrCompareNoCase(name, ACTION_NAMES[i]))
         return static_cast<int>(i);
   return -1;
}

DragPointCurve* GetCurve(IEditable* part)
{
   switch (part->GetItemType())
   {
   case eItemSurface: return &static_cast<Surface*>(part)->m_curve;
   case eItemRamp: return &static_cast<Ramp*>(part)->m_curve;
   case eItemRubber: return &static_cast<Rubber*>(part)->m_curve;
   case eItemFlasher: return &static_cast<Flasher*>(part)->m_curve;
   case eItemLight: return &static_cast<Light*>(part)->m_curve;
   case eItemTrigger: return &static_cast<Trigger*>(part)->m_curve;
   default: return nullptr;
   }
}

json PointsJson(const DragPointCurve* curve)
{
   json arr = json::array();
   for (const auto& dp : curve->GetPoints())
   {
      const Vertex3Ds& v = dp->GetVertex();
      arr.push_back({ { "x", Round(v.x, 2) }, { "y", Round(v.y, 2) }, { "z", Round(v.z, 2) }, { "smooth", dp->IsSmooth() }, { "slingshot", dp->m_slingshot }, { "calcHeight", Round(dp->GetCalcHeight()) } });
   }
   return arr;
}

void SetCurvePoints(DragPointCurve* curve, const json& points)
{
   curve->ClearPoints();
   for (const json& pt : points)
      curve->PushPoint(std::make_unique<DragPoint>(curve, pt.value("x", 0.f), pt.value("y", 0.f), pt.value("z", 0.f), pt.value("smooth", false)));
   for (size_t i = 0; i < points.size(); i++)
      curve->GetPoints()[i]->m_slingshot = points[i].value("slingshot", false);
}

bool IsEditing(Player& p) { return p.m_liveUI && p.m_liveUI->IsEditorUIOpened() && !p.m_liveUI->m_editorUI.IsInspectMode(); }

bool IsLiveCopy(Player& p) { return p.m_ptable->m_liveBaseTable != nullptr; }

string LiveCopyError() { return "A play session is running on a copy of the table: a change made now would only reach that copy and be lost when it ends. End a playtest with vpx_editor stop first; for a table launched for play, open it for editing with vpx_table open"s; }

ToolOutput WithLiveCopyNote(Player& p, json result)
{
   if (IsLiveCopy(p))
      result["warning"] = "Applied to the playtest copy only: it is lost when the playtest stops. Stop the playtest first to edit the table itself";
   return TextOutput(result);
}

string RequireEditor(Player& p)
{
   if (!p.m_liveUI || !p.m_liveUI->IsEditorUIOpened())
      return "The editor is not open: call vpx_editor open first"s;
   if (p.m_liveUI->m_editorUI.IsInspectMode())
      return "A playtest is running: stop it with vpx_editor stop before editing"s;
   return ""s;
}

// Record the part state for undo before an MCP edit (only meaningful while the editor is open on the base table)
bool TestHooksEnabled()
{
   static const bool enabled = std::getenv("VPX_MCP_TEST_HOOKS") != nullptr;
   return enabled;
}

void RecordEdit(Player& p, IEditable* part, const string& field, bool withMesh)
{
   if (IsEditing(p))
      p.m_liveUI->m_editorUI.RecordPartEdit(part, withMesh, field);
}

void RecordAction(Player& p, PinTable* table, const string& label, std::function<void()> undo, std::function<std::function<void()>()> snapshot)
{
   if (IsEditing(p) && p.m_ptable == table)
      p.m_liveUI->m_editorUI.RecordUndoAction(std::move(undo), std::move(snapshot), label);
   else
      table->SetNonUndoableDirty(SaveDirtyState::Dirty);
}

// The whole script is small enough to snapshot per edit
void RecordScriptEdit(Player& p, PinTable* table, const string& label, const string& before)
{
   const auto restore = [table](const string& text)
   {
      return [table, text]()
      {
         table->m_script_text = text;
         table->SetDirtyScript(SaveDirtyState::Dirty);
      };
   };
   RecordAction(p, table, label, restore(before), [table, restore]() { return restore(table->m_script_text); });
}

void RefreshPart(Player& p, IEditable* part)
{
   p.m_renderer->ReinitRenderable(part->GetIRenderable());
   if (part->GetIHitable() && p.m_physics)
      p.m_physics->Update(part);
}

void TranslatePart(Player& p, IEditable* part, float dx, float dy)
{
   part->Translate(Vertex2D(dx, dy));
   RefreshPart(p, part);
}

void PlaceParts(Player& p, const vector<IEditable*>& parts, float x, float y)
{
   if (parts.empty())
      return;
   Vertex2D centroid(0.f, 0.f);
   int n = 0;
   for (IEditable* part : parts)
      if (part->GetItemType() != eItemPartGroup)
      {
         const Vertex2D c = part->GetCenter();
         centroid.x += c.x;
         centroid.y += c.y;
         n++;
      }
   if (n == 0)
      return;
   const float dx = x - centroid.x / n, dy = y - centroid.y / n;
   for (IEditable* part : parts)
      if (part->GetItemType() != eItemPartGroup)
         TranslatePart(p, part, dx, dy);
}

json PartsJson(const vector<IEditable*>& parts)
{
   json arr = json::array();
   for (IEditable* part : parts)
   {
      json j { { "name", part->GetName() }, { "type", ItemTypeName(part->GetItemType()) } };
      if (part->GetPartGroup())
         j["group"] = part->GetPartGroup()->GetName();
      if (part->GetItemType() != eItemPartGroup)
      {
         const Vertex2D c = part->GetCenter();
         j["x"] = Round(c.x);
         j["y"] = Round(c.y);
      }
      arr.push_back(j);
   }
   return arr;
}

json PackInfoJson(const std::filesystem::path& path)
{
   json j { { "path", PathToUTF8(path) } };
   const auto pack = JSONSerializer::CreateReader(path);
   if (!pack)
   {
      j["valid"] = false;
      return j;
   }
   j["valid"] = true;
   json parts = json::array();
   int materials = 0, images = 0, sounds = 0, collections = 0;
   for (const std::filesystem::path& file : pack->ListFiles())
   {
      const string folder = PathToUTF8(file.parent_path());
      if (file.extension() != ".json")
         continue;
      if (folder == "parts")
         parts.push_back(PathToUTF8(file.stem()));
      else if (folder == "materials")
         materials++;
      else if (folder == "images")
         images++;
      else if (folder == "sounds")
         sounds++;
      else if (folder == "collections")
         collections++;
   }
   j["parts"] = parts;
   j["materials"] = materials;
   j["images"] = images;
   j["sounds"] = sounds;
   j["collections"] = collections;
   return j;
}

bool IsTablePack(const std::filesystem::path& path)
{
   const auto pack = JSONSerializer::CreateReader(path);
   return pack && std::ranges::any_of(pack->ListFiles(), [](const std::filesystem::path& file) { return file == "table.json"; });
}

vector<std::filesystem::path> LibraryFolders()
{
   // Same list as the editor's Part Library panel: the shipped assets/library folder first, unless the user removed it (an entry prefixed with '-')
   const std::filesystem::path defaultFolder = (g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets) / "library").lexically_normal();
   const auto key = [](const std::filesystem::path& folder) { return lowerCase(PathToUTF8(folder.lexically_normal())); };
   vector<std::filesystem::path> folders;
   std::set<string> excluded;
   const string list = g_settingsService.GetAppSettings().GetEditor_PartLibraryFolders();
   size_t start = 0;
   while (start <= list.size())
   {
      const size_t end = list.find(';', start);
      const string entry = list.substr(start, end == string::npos ? string::npos : end - start);
      if (!entry.empty() && entry[0] == '-')
         excluded.insert(key(PathFromUTF8(entry.substr(1))));
      else if (!entry.empty())
         folders.push_back(PathFromUTF8(entry));
      if (end == string::npos)
         break;
      start = end + 1;
   }
   if (!excluded.contains(key(defaultFolder)) && std::ranges::none_of(folders, [&](const std::filesystem::path& folder) { return key(folder) == key(defaultFolder); }))
      folders.insert(folders.begin(), defaultFolder);
   return folders;
}

CComObject<PinTable>* LoadDonorTable(const std::filesystem::path& path, string& error)
{
   if (path.empty() || !std::filesystem::exists(path))
   {
      error = "Table not found: "s + PathToUTF8(path);
      return nullptr;
   }
   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef();
   VPXFileFeedback feedback;
   const HRESULT hr = table->LoadGameFromFilename(path, feedback);
   if (FAILED(hr) && hr != APPX_E_BLOCK_HASH_INVALID && hr != APPX_E_CORRUPT_CONTENT)
   {
      table->Release();
      error = "Failed to load "s + PathToUTF8(path);
      return nullptr;
   }
   return table;
}

// Saves the edited table like the editor does: with the editor open on it, through the editor (it saves the authored part visibility, not its
// display overrides, and sets the undo clean point); otherwise directly
bool SaveTableFile(Player& p, PinTable* table, const std::filesystem::path& target)
{
   // Through the editor when it is open on this table: it saves the authored part visibility and sets the undo clean point, and during a
   // playtest it copies what the user edited in the 'Live' tabs back to the startup table before writing it
   if (p.m_liveUI && p.m_liveUI->IsEditorUIOpened() && (p.m_ptable == table || (p.m_liveUI->m_editorUI.IsInspectMode() && p.m_ptable->m_liveBaseTable == table)))
      return p.m_liveUI->m_editorUI.SaveTableBlocking(target);
   VPXFileFeedback feedback;
   if (FAILED(target.empty() ? table->Save(feedback) : table->SaveAs(target, feedback)))
      return false;
   table->SetDirty(SaveDirtyState::Clean);
   return true;
}

void AddPackSaveReport(const PinTable* table, json& result)
{
   const PackSaveReport& report = table->m_packSaveReport;
   if (!report.fileFailures.empty())
   {
      json failures = json::array();
      for (const auto& [file, error] : report.fileFailures)
         failures.push_back(json { { "file", PathToUTF8(file) }, { "error", error } });
      result["fileFailures"] = failures;
   }
   if (report.tempPreserved)
      result["completeCopy"] = PathToUTF8(report.tempPath);
   if (table->m_packInventory)
      if (const vector<std::filesystem::path> pending = table->m_packInventory->PendingUnclassified(); !pending.empty())
      {
         json files = json::array();
         for (const std::filesystem::path& file : pending)
            files.push_back(PathToUTF8(file));
         result["unclassifiedFiles"] = files;
         result["unclassifiedNote"] = "files of the pack folder that are not part of the table: saves leave them alone; vpx_table pack_files marks them kept or deletable";
      }
}

bool WriteTableSnapshot(Player& p, PinTable* table, const std::filesystem::path& path, string& error)
{
   const bool editing = IsEditing(p) && p.m_ptable == table;
   if (editing)
      for (IEditable* part : table->GetParts())
         p.m_liveUI->m_editorUI.BeginPartEdit(part);
   VPXFileFeedback feedback;
   InMemStructuredStorage storage;
   const HRESULT hr = table->SaveToStorage(&storage, feedback);
   if (editing)
      for (IEditable* part : table->GetParts())
         p.m_liveUI->m_editorUI.EndPartEdit(part);
   if (FAILED(hr))
   {
      error = "could not serialize the table"s;
      return false;
   }
   std::error_code ec;
   if (path.has_parent_path())
      std::filesystem::create_directories(path.parent_path(), ec);
   bool written = false;
   {
      POLE::Storage fileStorage(POLE::PathToFilename(path).c_str());
      if (fileStorage.open(true, true, true) && fileStorage.result() == POLE::Storage::Ok)
      {
         written = storage.WriteToStorage(fileStorage);
         fileStorage.close();
         written &= !fileStorage.hasWriteError();
      }
   }
   if (!written)
   {
      error = "could not write "s + PathToUTF8(path);
      return false;
   }
   return true;
}

std::filesystem::path CheckpointFolder(const PinTable* table)
{
   if (table->m_filename.empty())
      return std::filesystem::path();
   return table->m_filename.parent_path() / (PathToUTF8(table->m_filename.stem()) + ".checkpoints");
}

string SafeFileStem(const string& name)
{
   string out;
   for (const char c : name)
      out += (isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == ' ') ? c : '_';
   while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
      out.pop_back();
   return out;
}

string UnsavedChangesError(Player& p, const bool discard)
{
   if (discard || p.m_playMode == Player::PlayMode::Frontend)
      return string();
   const PinTable* const table = p.m_ptable->m_liveBaseTable ? p.m_ptable->m_liveBaseTable : p.m_ptable;
   if (table->GetDirtyState() == SaveDirtyState::Clean)
      return string();
   return "The current table has unsaved changes that this would discard: save it first (vpx_editor save, or vpx_table save_as for a table without a file), or pass discard:true to lose them"s;
}

string FrontendError(Player& p, const string& tool, const json& args)
{
   if (p.m_playMode != Player::PlayMode::Frontend)
      return string();
   const string action = args.value("action", ""s);
   const bool allowed = tool == "vpx_status" || tool == "vpx_job" || tool == "vpx_screenshot"
      || (tool == "vpx_table" && (action == "open" || action == "new" || action == "settings" || action == "catalog"))
      || (tool == "vpx_library" && (action == "list" || action == "inspect" || action == "get_script"));
   return allowed ? string() : "VPX is showing its frontend: no table is loaded. Open one with vpx_table open path:<table> (or vpx_table new for a blank one), the editor then opens on it"s;
}

json StatusJson(Player& player)
{
   json j;
   j["tablePath"] = PathToUTF8(player.m_ptable->m_filename);
   j["tableName"] = player.m_ptable->m_title;
   j["tableWidth"] = player.m_ptable->m_right - player.m_ptable->m_left;
   j["tableHeight"] = player.m_ptable->m_bottom - player.m_ptable->m_top;
   switch (player.m_playMode)
   {
   case Player::PlayMode::Play: j["playMode"] = "Play"; break;
   case Player::PlayMode::LiveEdit: j["playMode"] = "LiveEdit"; break;
   case Player::PlayMode::FullEdit: j["playMode"] = "FullEdit"; break;
   case Player::PlayMode::CaptureAttract: j["playMode"] = "CaptureAttract"; break;
   case Player::PlayMode::Frontend:
      j["playMode"] = "Frontend";
      j["frontend"] = "VPX is showing its frontend (the table browser it starts with when launched without a table): no table is loaded. vpx_table open path:<table> or vpx_table new starts an editing session";
      break;
   default: j["playMode"] = "Unknown"; break;
   }
   j["playing"] = player.IsPlaying();
   j["gameTimeMs"] = player.m_time_msec;
   j["fps"] = Round(player.m_fps, 1);
   j["balls"] = player.m_vball.size();
   j["vr"] = player.IsVR();
   j["editorOpened"] = player.m_liveUI && player.m_liveUI->IsEditorUIOpened();
   j["isLiveCopy"] = player.m_ptable->m_liveBaseTable != nullptr;
   j["scriptRunning"] = player.m_scriptInterpreter != nullptr;
   j["canUndo"] = IsEditing(player) && player.m_liveUI->m_editorUI.CanUndo();
   j["canRedo"] = IsEditing(player) && player.m_liveUI->m_editorUI.CanRedo();
   if (j["canUndo"])
      j["nextUndo"] = player.m_liveUI->m_editorUI.UndoLabel();
   if (j["canRedo"])
      j["nextRedo"] = player.m_liveUI->m_editorUI.RedoLabel();
   if (player.m_liveUI && player.m_liveUI->IsEditorUIOpened())
   {
      json selection = json::array();
      for (IEditable* part : player.m_liveUI->m_editorUI.GetSelectedParts())
         selection.push_back(part->GetName());
      j["selection"] = selection;
      j["layout"] = player.m_liveUI->m_editorUI.GetLayoutInfo()["layout"];
      j["changeSeq"] = player.m_liveUI->m_editorUI.GetUndoLog().ChangeSeq(); // vpx_changes: edits made in the editor so far
   }
   j["mcpPort"] = McpServer::Get().GetPort();
   j["mcpEditsSinceSave"] = McpServer::Get().GetEditsSinceSave();
   if (player.m_audioPlayer)
      j["musicPlaying"] = player.m_audioPlayer->IsMusicPlaying();
   if (const int marks = UnsavedMarkCount(player); marks > 0)
      j["unsavedMarks"] = json { { "count", marks }, { "warning", "the sketch marks only live in this session: the table has no file yet, save it (vpx_table save_as) to keep them" } };
   AddSidecarWarning(player.m_ptable->m_liveBaseTable ? player.m_ptable->m_liveBaseTable : player.m_ptable, j);
   static const auto startup = std::chrono::steady_clock::now();
   j["uptimeMinutes"] = std::chrono::duration_cast<std::chrono::minutes>(std::chrono::steady_clock::now() - startup).count();
#ifdef __APPLE__
   // The crash report folder is scanned at most once a minute, vpx_status is called often
   static std::filesystem::path newest;
   static std::filesystem::file_time_type newestTime;
   static std::chrono::steady_clock::time_point scanned;
   if (const char* home = getenv("HOME"); home && (scanned == std::chrono::steady_clock::time_point() || std::chrono::steady_clock::now() - scanned > std::chrono::minutes(1)))
   {
      scanned = std::chrono::steady_clock::now();
      newest.clear();
      std::error_code ec;
      for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(home) / "Library/Logs/DiagnosticReports", ec))
      {
         const string fn = entry.path().filename().string();
         if (fn.rfind("VPinballX", 0) != 0 || entry.path().extension() != ".ips")
            continue;
         const auto t = entry.last_write_time(ec);
         if (newest.empty() || t > newestTime)
         {
            newest = entry.path();
            newestTime = t;
         }
      }
   }
   if (!newest.empty())
   {
      const auto age = std::chrono::duration_cast<std::chrono::minutes>(std::filesystem::file_time_type::clock::now() - newestTime).count();
      if (age <= 24 * 60)
      {
         static std::filesystem::path summarized;
         static json summary;
         if (summarized != newest)
         {
            summarized = newest;
            summary = CrashReportJson(newest);
         }
         j["lastCrashReport"] = json { { "path", PathToUTF8(newest) }, { "ageMinutes", age } };
         if (!summary.is_null())
            j["lastCrashReport"].update(summary);
      }
   }
#endif
   static bool exitReported = false;
   if (json lastExit = LastExitJson(); !lastExit.is_null())
   {
      if (exitReported)
         for (const char* key : { "lastLogLines", "crash" })
            lastExit.erase(key);
      exitReported = true;
      j["lastExit"] = lastExit;
   }
   return j;
}

CComObject<PinTable>* LoadTableForSwitch(const std::filesystem::path& path, string& error, const string& templ)
{
   static const std::map<string, const char*> templates = { { "", "blankTable.vpz" }, { "blank", "blankTable.vpz" }, { "stripped", "strippedTable.vpz" }, { "example", "exampleTable.vpz" }, { "lightseq", "lightSeqTable.vpz" } };
   const auto templateFile = templates.find(lowerCase(templ));
   if (path.empty() && templateFile == templates.end())
   {
      error = "template is blank (default: playfield, flippers, cabinet and lighting), stripped (nothing at all), example (the full example game) or lightseq (the light sequence demo)"s;
      return nullptr;
   }
   if (!path.empty() && !std::filesystem::exists(path))
   {
      error = "File not found: "s + PathToUTF8(path);
      return nullptr;
   }
   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef();
   VPXFileFeedback feedback;
   if (path.empty())
   {
      table->m_glassTopHeight = table->m_glassBottomHeight = 210;
      for (int i = 0; i < 16; i++)
         table->m_rgcolorcustom[i] = RGB(0, 0, 0);
      table->LoadGameFromFilename(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, templateFile->second), feedback);
      table->m_title = "Table1"s;
      table->GetSettings().SetIniPath(std::filesystem::path());
      table->m_filename.clear();
   }
   else
   {
      const HRESULT hr = table->LoadGameFromFilename(path, feedback);
      if (FAILED(hr) && hr != APPX_E_BLOCK_HASH_INVALID && hr != APPX_E_CORRUPT_CONTENT)
      {
         table->Release();
         error = "Failed to load "s + PathToUTF8(path);
         return nullptr;
      }
   }
   return table;
}

int UnsavedMarkCount(Player& p)
{
   const VPX::Sketch::Store& store = VPX::Sketch::Store::For(p.m_ptable);
   return store.Path().empty() ? static_cast<int>(store.Snapshot().size()) : 0;
}

json CrashReportJson(const std::filesystem::path& path)
{
   std::ifstream in(path, std::ios::binary);
   if (!in)
      return json();
   string header;
   std::getline(in, header);
   const string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
   const json report = json::parse(body, nullptr, false);
   if (!report.is_object())
      return json();
   json j = json::object();
   if (const json ex = report.value("exception", json()); ex.is_object())
   {
      j["exception"] = ex.value("type", ""s) + (ex.contains("signal") ? " (" + ex.value("signal", ""s) + ")" : ""s);
      if (ex.contains("subtype"))
         j["detail"] = ex.value("subtype", ""s);
   }
   if (report.contains("captureTime"))
      j["time"] = report.value("captureTime", ""s);
   const json images = report.value("usedImages", json::array());
   const json threads = report.value("threads", json::array());
   const size_t faulting = report.value("faultingThread", static_cast<size_t>(0));
   if (faulting < threads.size() && threads[faulting].is_object())
   {
      const json& thread = threads[faulting];
      j["thread"] = thread.contains("name") ? thread.value("name", ""s) : thread.value("queue", "thread "s + std::to_string(faulting));
      json frames = json::array();
      for (const json& frame : thread.value("frames", json::array()))
      {
         if (frames.size() >= 8)
            break;
         const size_t image = frame.value("imageIndex", static_cast<size_t>(0));
         const string imageName = image < images.size() ? images[image].value("name", "?"s) : "?"s;
         if (frames.empty())
            j["topImage"] = imageName;
         if (const string imagePath = image < images.size() ? images[image].value("path", ""s) : ""s; !j.contains("topAppImage") && !imagePath.empty() && imagePath.rfind("/usr/lib/", 0) != 0 && imagePath.rfind("/System/", 0) != 0)
            j["topAppImage"] = imageName;
         frames.push_back(imageName + "  " + (frame.contains("symbol") ? frame.value("symbol", ""s) + " + " + std::to_string(frame.value("symbolLocation", 0)) : "+" + std::to_string(frame.value("imageOffset", 0))));
      }
      j["frames"] = frames;
   }
   return j;
}

static time_t LogLineTime(const string& line)
{
   std::tm tm {};
   std::istringstream in(line.substr(0, min(line.size(), static_cast<size_t>(19))));
   in >> std::get_time(&tm, "%Y-%m-%d %H:%M:%S");
   if (in.fail())
      return 0;
   tm.tm_isdst = -1;
   return mktime(&tm);
}

json LastExitJson()
{
   static bool computed = false;
   static json result;
   if (computed)
      return result;
   computed = true;
   const std::filesystem::path logPath = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences, "vpinball.log");
   std::ifstream in(logPath, std::ios::binary);
   if (!in)
      return result;
   in.seekg(0, std::ios::end);
   const std::streamoff size = in.tellg();
   const std::streamoff tail = min(size, static_cast<std::streamoff>(2 * 1024 * 1024));
   in.seekg(size - tail);
   string text(static_cast<size_t>(tail), '\0');
   in.read(text.data(), tail);
   vector<string> lines;
   {
      std::istringstream stream(text);
      for (string line; std::getline(stream, line);)
      {
         if (!line.empty() && line.back() == '\r')
            line.pop_back();
         lines.push_back(line);
      }
   }
   vector<size_t> starts;
   for (size_t i = 0; i < lines.size(); i++)
      if (lines[i].find("] Starting VPX - ") != string::npos)
         starts.push_back(i);
   if (starts.size() < 2)
      return result;
   const size_t first = starts[starts.size() - 2], end = starts.back();
   bool quit = false;
   string how;
   for (size_t i = first; i < end; i++)
      if (lines[i].find("] Closing VPX...") != string::npos || lines[i].find("] Closing from application quit") != string::npos || lines[i].find("] Closing from signal") != string::npos)
      {
         quit = true;
         if (how.empty())
            if (const size_t at = lines[i].find("] Closing"); at != string::npos)
               how = lines[i].substr(at + 2);
      }
   const time_t started = LogLineTime(lines[first]), ended = end > first ? LogLineTime(lines[end - 1]) : 0, restarted = LogLineTime(lines[end]);
   result = json { { "exit", quit ? "quit" : "unknown" }, { "started", lines[first].substr(0, min(lines[first].size(), static_cast<size_t>(19))) },
      { "ended", lines[end - 1].substr(0, min(lines[end - 1].size(), static_cast<size_t>(19))) } };
   if (started != 0 && ended >= started)
      result["uptimeSeconds"] = static_cast<int64_t>(ended - started);
   if (quit)
      result["how"] = how;
#ifdef __APPLE__
   if (!quit && started != 0 && restarted != 0)
      if (const char* home = getenv("HOME"))
      {
         std::error_code ec;
         std::filesystem::path report;
         time_t reportTime = 0;
         for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(home) / "Library/Logs/DiagnosticReports", ec))
         {
            const string fn = entry.path().filename().string();
            struct stat st {};
            if (fn.rfind("VPinballX", 0) != 0 || entry.path().extension() != ".ips" || stat(entry.path().c_str(), &st) != 0)
               continue;
            if (st.st_mtime >= started && st.st_mtime <= restarted + 120 && st.st_mtime > reportTime)
            {
               report = entry.path();
               reportTime = st.st_mtime;
            }
         }
         if (!report.empty())
         {
            result["exit"] = "crash";
            json crash = CrashReportJson(report);
            if (crash.is_null())
               crash = json::object();
            crash["report"] = PathToUTF8(report);
            result["crash"] = crash;
         }
      }
#endif
   if (result["exit"] == "unknown")
      result["note"] = "the previous run left no shutdown line in the log and no crash report: it was killed, or the report is still being written";
   json last = json::array();
   for (size_t i = end - first > 10 ? end - 10 : first; i < end; i++)
      last.push_back(lines[i].substr(0, min(lines[i].size(), static_cast<size_t>(300))));
   result["lastLogLines"] = last;
   return result;
}

json SettingSourceJson(Player& p, const string& key)
{
   const size_t dot = key.rfind('.');
   if (dot == string::npos || dot == 0 || dot + 1 >= key.size())
      return json { { "error", "key must be <Section>.<Name> as in the ini file, e.g. Plugin.WebView.Enable or Player.BGSet" } };
   const string section = key.substr(0, dot), name = key.substr(dot + 1);
   PinTable* const table = p.m_ptable->m_liveBaseTable ? p.m_ptable->m_liveBaseTable : p.m_ptable;
   const Settings& settings = table->GetSettings();
   const auto read = [&section, &name](const std::filesystem::path& path)
   {
      json j { { "path", PathToUTF8(path) }, { "exists", !path.empty() && FileExists(path) }, { "defined", false } };
      if (!j["exists"].get<bool>())
         return j;
      mINI::INIFile file(path);
      mINI::INIStructure ini;
      if (file.read(ini) && ini.has(section) && ini[section].has(name) && !ini[section][name].empty())
      {
         j["defined"] = true;
         j["value"] = ini[section][name];
      }
      return j;
   };
   const json tableIni = read(table->m_filename.empty() ? std::filesystem::path() : table->GetSettingsFileName());
   const json globalIni = read(g_settingsService.GetAppSettings().GetIniPath());
   json j { { "key", key }, { "section", section }, { "name", name }, { "tableIni", tableIni }, { "globalIni", globalIni } };
   const char* source = tableIni["defined"].get<bool>() ? "table ini" : globalIni["defined"].get<bool>() ? "global ini" : "default";
   if (const auto id = Settings::GetRegistry().GetPropertyId(section, name))
   {
      switch (id->type)
      {
      case VPX::Properties::PropertyRegistry::StoreType::Float: j["value"] = Round(settings.GetFloat(*id), 4); break;
      case VPX::Properties::PropertyRegistry::StoreType::Int: j["value"] = settings.GetInt(*id); break;
      case VPX::Properties::PropertyRegistry::StoreType::String: j["value"] = settings.GetString(*id); break;
      default: break;
      }
      j["registered"] = true;
      if (const auto* def = Settings::GetRegistry().GetProperty(*id); def && !def->m_label.empty())
         j["label"] = def->m_label;
   }
   else
   {
      j["registered"] = false;
      if (tableIni["defined"].get<bool>())
         j["value"] = tableIni["value"];
      else if (globalIni["defined"].get<bool>())
         j["value"] = globalIni["value"];
      j["registeredNote"] = "no loaded component declares this setting (a plugin declares its own when it loads): the value is the raw ini text, null when neither file sets it";
   }
   j["source"] = source;
   j["note"] = "value is what this session reads (in-memory changes not saved yet included). A table ini only keeps the values that differ from the global ini: when VPX saves the settings it drops a key equal to the global value, so a table override that repeats the global value disappears from the file";
   return j;
}

SimTrace g_lastSimTrace;

json Schema(json properties, json required)
{
   return json { { "type", "object" }, { "properties", std::move(properties) }, { "required", std::move(required) } };
}

json Prop(const char* type, const char* description) { return json { { "type", type }, { "description", description } }; }

json PointsProp(const char* description) { return json { { "type", "array" }, { "items", json { { "type", "object" } } }, { "description", description } }; }

}
