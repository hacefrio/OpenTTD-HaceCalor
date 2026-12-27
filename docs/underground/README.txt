OpenTTD Underground
===================
(Guía en español: LEEME.txt)

A modified version of OpenTTD (https://www.openttd.org) in which you can build
under the ground: rails, curves, signals, stations, depots, roads, trams and
bridges, at any depth, also inside mountains and under the sea. It also has
tolls, lines, statistics, contracts, events, and tools that make building
easier.


How to install it
-----------------
1. Unpack the .zip in any folder.
2. Open openttd.exe.

Nothing else has to be installed: it includes the free OpenGFX graphics. Saved
games and settings go to Documents\OpenTTD, as in the normal OpenTTD.

For sound (and the echo of the trains in the tunnels), download OpenSFX from
inside the game: main menu > "Online Content" > search for "OpenSFX".


Language
--------
Choose it in "Game options". What is new is in English, Spanish, Brazilian
Portuguese, French, German, Italian, Polish, Russian, Simplified Chinese and
Japanese. In the other languages it appears in English.


Tutorial
--------
If this is your first time, open the help menu (?) > "Underground tutorial", or
the green "Tutorial" button of the "Underground and bridges" window. It has 12
steps inside your own game. "Show me" marks the button to use.


Ramps, curved bridges and levels
--------------------------------
The normal rail, road and tram toolbars have new buttons below:

- Ramp up / Ramp down: build a straight rail or road and click on the tile after
  its end. The ramp goes up or down one level, and the view follows it. You can
  put several one after another.
- Arrows and level: change the level you see and build on. From the surface, the
  air is above and the underground below. Click on the name of the level to
  return to the surface.
- Automatic viaduct / Automatic tunnel (rail toolbar): it is built complete,
  with its ramps. Drag for a straight one, or click on several points and again
  on the last one: the game joins the points with curves. Before building, blue
  shows where it goes. Ctrl: higher or deeper. Shift: see the cost.
- More...: opens the "Underground and bridges" window, with the rest.

To make a bridge with curves and several heights by hand:
1. Build a straight rail on flat land and press "Ramp up" on the next tile.
2. Up there, build as on the ground: curves, diagonals, junctions, signals.
   Signals can also be placed from the surface view: click on the track of the
   viaduct.
   The ground below is shown darker. While building, blue is where you can
   build and red where you can't.
3. Another ramp changes the height. End with "Ramp down" to the ground.

Rules in the air: at least one level above the ground, and at most the maximum
height of bridges (12). Pillars stand on free land, trees, water, rails or
roads. Between two bridges, one above the other, one level stays free.


Where everything is
-------------------
- "My network" button of the main toolbar (the map with three coloured lines):
  lines, waiting passengers, map of lines, ticket prices, concessions,
  underground and bridges, list of works, side cut, contracts, alerts, track
  maintenance and options of the mod.
- Graphs menu: all the graphs, the annual report and the statistics.
- Rail, road and tram toolbars: ramps, levels, automatic tunnel and viaduct.
- Help menu (?): underground tutorial.
If the game window is very narrow, "My network" appears in the map menu.


Playing under the ground
------------------------
"More..." in the construction toolbar, or the "My network" menu, opens the
"Underground and bridges" window. The levels are at the top. Below there are
four tabs: View, Build, Copy and Plan. Undo and the Tutorial are always visible.

To change level:

- Surface / Up 1 level / Down 1 level: changes the level you see. Ctrl+U (down)
  and Ctrl+Shift+U (up) work too, and so does the depth bar that works like a
  lift (click, drag or mouse wheel).

Build tab:
- Entrance underground: build a rail or road to the place where you want to go
  down and click on the next tile (on a hillside or on flat land). The view
  takes you to the level below.
- Ramp up / down: changes level under the ground, always following the rail or
  road that arrives at the tile.
- Dig out area: drag to dig a whole cavern at once.
- Automatic tunnel: drag, or mark points with clicks, on the surface, and it
  builds the entrances, the ramps and the rails in one go.
- Automatic viaduct: the same, but up high, on pillars.
- Ventilation shaft: without one within 6 tiles, steam and diesel trains, buses
  and lorries go at half speed under the ground.
- Build rails on this level: opens the normal rail toolbar.
- Renew rail: drag over an area to make worn rails like new.
- Viaduct style: concrete, steel or brick. It applies to all the viaducts of
  your company, and you can change it whenever you like, for free.

View tab:
- Built higher up / Built deeper down: jumps to the levels where you have built
  something.
- Side cut: shows the ground from the side, with your tunnels at their depth.
- Neighbour levels: shows in blue what is built just above and just below.
- Faded surface: the city is faint, and your tunnels, stations and caverns
  appear below it. Useful for planning a metro.
- Tunnels from above: on the surface, marks where you have tunnels below.
- List of works: your stations, ramps, depots and shafts under the ground,
  sorted by level; click to go to each one.

Colours under the ground:
- brown: earth, in the first 3 levels below the ground;
- grey: rock, down to 8 levels;
- dark grey: deep stone;
- lighter: lit rock, close to your works;
- striped: towns, rails or other constructions are above, on the surface;
- black: air (there is no ground at that height);
- red: a tile where you can't build.

There is a short fade when changing level. Turn it off in the settings of the
game, searching for "fade".

There are hidden mines of coal and ore in the rock: a station on the same level
that reaches them receives the cargo.


Building more easily
--------------------
This is in the Copy and Plan tabs of the "Underground and bridges" window:

- Copy / Paste: copy an area (rails, signals, depots, roads, ramps, stations,
  stops and bridges) and paste it on the same level or another one. Shift+click
  on Paste shows the cost.
- Turn / Mirror: gives what you copied a quarter turn, or mirrors it, before
  pasting. Under the mouse, blue is what fits and red what doesn't.
- Save / Templates: saves what you copied with a name, to use it later in any
  game. They are kept in Documents\OpenTTD\templates.
- Undo (or Ctrl+Z): removes the last thing you built and returns 75% of what
  you paid. A whole paste is undone in one go. It remembers the last 30 actions.
  It doesn't work in multiplayer, and is forgotten when you close the game.
- Redo (or Ctrl+Y): builds again what you last undid.
- Draw plan: while it is on, what you build is drawn in blue and costs nothing:
  rails, roads, stations, stops, depots, signals, bridges, tunnels and ramps.
  Placing the same thing again removes it, and the demolition tool erases from
  the plan. "Build plan" builds it all (Shift+click shows the cost) and "Erase
  plan" throws it away. The word Plan of the tab is yellow while it is on.


Rules
-----
- There must be ground left above what you build.
- Between two tunnels, one above the other, one level of rock must remain.
- Under rivers and the sea you must leave one level of rock, and digging costs
  three times as much. Tunnels 2 or 3 levels under the water can leak (which
  costs repairs); at 4 or more levels they don't.
- Digging costs more the deeper you go.
- Everything underground pays upkeep each month (ventilation and, under the
  water, pumps).
- Passengers don't like to go down to deep stations. Escalators (a button in
  the station window) reduce that effect.
- Large towns ask for a metro. The first company that builds an underground
  station nearby and serves it gets a bonus.


Stations
--------
- Payment for each leg: if a trip uses several vehicles or companies, each one
  is paid for its own leg when it drops off the passengers or cargo, according
  to how far it brought them and its own time. "My network" > "Connections with
  other companies" shows how many each one brought you and how much you earned.
- Ticket prices: in "My network" > "Ticket prices..." you change what you
  charge: for all your lines, by kind of transport or for one line. Cheaper
  brings more people. If several companies make the same trip, some passengers
  choose the cheapest one and others the fastest.
- Transfer: joins two nearby stations with a corridor (on different levels, or
  both on the surface). Cargo moves from one to the other.
- Private / Common: at a common station any company or AI can load and unload,
  and join its own station to it with a transfer corridor. Trains can stop at
  any platform, but they need their own rails (or open tracks) to get there.
- Reserved stops: when building a bus or lorry stop you choose "Everybody" or
  "Only me", also inside a common station. Change it later with the "Reserved"
  button of the station, or with Ctrl+click on a single stop.
- Several airports: a station can have up to 8. Build one next to the station
  and it joins by itself, or choose which one to join with Ctrl+click. Each
  aircraft goes to the least busy one that suits it. If it says the station is
  too spread out, raise "Maximum station spread" in the settings (it starts at
  12 tiles).
- Common stops: each town has at least one stop of its own on its streets, and
  builds more as it grows (up to 5). It has a bus stop for passengers and a
  lorry stop for mail and freight. Any company can use it and add bus, lorry or
  tram stops next to it. Nobody can close it, and a part can only be removed if
  no vehicles of another company use it.
  To connect a train or metro, build your station nearby and join them with
  "Transfer". If you build a stop right next to the town stop, it joins it; with
  Ctrl you can choose a separate station.
- Destinations (in the town window): where the passengers of the town would
  like to go, and how many you carry.


Signals and trains
------------------
- Tunnels, normal bridges and ramps: with the signal tool, click on the mouth
  where the trains should enter. That lets several in at once. Another click
  changes the direction. They are one-way, and you must leave room for a whole
  train after the exit.
- Rules: in the signal window press "Rules" and click on a signal. It forbids
  the way, or makes trains avoid it, according to their cargo, next stop, group,
  length, speed and more. They are useful where there is another way. An orange
  dot marks the signals with rules.
- Model train: in the group window, "Choose model train" and click on a train.
  The others of the group change to that design when they pass through a depot.
- Trains longer than the platform: double-click on the station, in the orders,
  until it says "[loads in parts]".
- Conditional orders: they can now look at the cargo waiting or the free
  platforms of the next station.


Growth of the towns
-------------------
- Towns grow faster the better their transport is.
- Ranks: village, town (1,000 inhabitants), city (5,000), big city (10,000) and
  metropolis (25,000). A big city wants trains, and a metropolis wants a metro
  or elevated trains.
- From the city rank on, tall buildings appear in the centre and next to train
  stations. Skyscrapers only appear in a metropolis.
- "Growth" button in the town window: the score of its transport and what would
  help most.
- It can be turned off in the options of the mod.


Roads and tolls
---------------
- In new games, towns grow on a 3x3 grid. Change it in the settings, before
  creating the map.
- Toll booth: a button in the road toolbar (key P), on roads of your company. It
  has three fees: cars, buses and lorries. The competition drives around
  expensive booths, and the town is annoyed if the fee is very high.
- Concessions: "My network" > "Concessions: tolls and fees..." shows how much
  each booth, common station and your open tracks bring in, and in how many
  years they pay off. You change the fees there. Vehicles of other companies pay
  when they stop at your common stations. They don't pay at the stops they built
  themselves, nor at the stops of the towns.
- Finances: tolls, use of tracks and stations, contracts and the underground
  have separate lines, both for what you earn and what you pay.
- Private cars: each month people travel within their town and to large or
  nearby towns. They choose the fastest way according to the speed of the road,
  the jams and the tolls. If your road, bridge or tunnel shortens the trip it
  attracts more cars, and they pay at your booth. With the normal fee, some make
  a detour of 5 to 15 tiles to avoid paying.
- Cars appear on the roads you are looking at. They are only a drawing: in
  My network > "Options of the mod" you choose none, some or many.
- With a lot of traffic there are jams, and vehicles go slower.
- Highways: in the road toolbar, "Highway" (key H). Click on the start, on the
  points it should pass through, and twice on the end. It makes both
  carriageways, the curves and the bridges. "Interchange" (key I), on a straight
  piece of your highway, puts a bridge with entries and exits for both
  directions.
- My network > "Options of the mod" > "Junctions on roads of companies": choose
  who can join roads to the middle of yours: only you, other companies or
  everybody. Towns are blocked at first. Existing junctions are not removed.


Orders and lines
----------------
- Return trip: adds the orders back (1,2,3 becomes 1,2,3,2).
- Reverse: turns the orders around (1,2,3 becomes 3,2,1).
- Lines window ("My network" menu):
  - Spread: keeps the vehicles the same distance apart.
  - Add automatically: buys another vehicle when cargo piles up.
  - Frequency: asks for "one vehicle every N days". Each month the line adds a
    vehicle, or sends one to the depot to be sold, until it is met.
- Scheduled departures (timetable window of a vehicle): choose a station in the
  list and press "Departures..." so that one vehicle leaves every N days.
  - "Shift..." moves the departures some days. All lines use the same clock, so
    you can coordinate the connections between them.
  - The window shows the next departures and how many vehicles are needed.
  - While it waits for its departure, the vehicle occupies the platform.
- Passengers waiting for each line ("My network" menu, or "Waiting" button in
  the lines window): your lines, starting with the one that has most people
  waiting, and the stops of each one with how many wait there. Those who can
  take any vehicle count for every line that stops there.
- On the metro platforms you see more people the more passengers wait.


Contracts, events and wear
--------------------------
My network > "Contracts and events":

- Contracts: towns and industries offer "deliver N of a cargo in one year", with
  a reward in money and a better rating in the town. Select one and press
  "Accept". If you don't fulfil it in time, the town is annoyed.
- Challenges: goals with a time limit and a medal, in "My network" >
  "Challenges...". Choose one and press "Start"; it works in any game, and only
  one at a time. Gold if you do it in half the time, silver in three quarters,
  bronze if you just make it.
- Tenders: a town wants a highway or a train to another one. Choose the tender,
  press "Bid..." and say how much you ask for. The cheapest bid wins. You get
  25% when you win and the rest when it is finished. If you fail, you return the
  advance and pay a 10% fine. What you build is yours, and you can put a toll
  booth on it. The rivals bid too.
- Random events, with their news:
  - festival: the town gives twice the passengers and mail (30 days);
  - tourists: 1.5 times more passengers and mail (90 days);
  - strike: the industry stops producing (30 days);
  - boom: the industry produces twice as much (60 days).
- Track wear: after 2,500 train passes, the rail slows them to 3/4 of their
  speed; after 5,000, to half. "Renew rail" fixes it. The "?" button on a rail
  shows its wear.
- Smart alerts: a vehicle stopped for 20 days, a station with a lot of cargo
  waiting, a line that loses money for 3 months, very worn rails and a contract
  about to expire.

Events, wear, alerts and the new town stops can be turned off in My network >
"Options of the mod".

My network > "Options of the mod" > "Length of a year": makes the calendar
slower, to have more time in each period. Money keeps its normal pace.

My network > "Track maintenance": each month it renews the most worn rails by
itself, from the wear you choose and without spending more than the maximum you
set. Trains slow down from 50% wear; at 45% they don't get to slow down.

My network > "Alerts": a list of the current problems. Click to go to the place,
double-click to open the window where it is fixed. "Ignore" hides one.


Statistics and maps
-------------------
- Map of lines ("My network" menu): a plan of your lines in colours, with their
  stations. Click on a station to go there; click on a line to highlight it.
  "Diagram" arranges it like a metro plan: lines go around the stations where
  they don't stop, and run side by side if they share the way. The wheel zooms,
  the right button moves the map, and leaving the mouse on a station shows its
  lines.
- Map over the whole screen: zoom out beyond the maximum, or look for it in the
  map menu.
- Graphs: population, profit of each line and traffic of each toll booth.
- In all the graphs, also the original ones:
    Style: lines, smooth lines, areas, bars or pie (pie is not offered in the
      graphs where it makes no sense).
    Mouse over it: exact values of that period.
    Wheel: zoom in or out. Ctrl+wheel: move forward or back in time.
      Double-click: see everything.
    Compare: the last 12 periods over the 12 before them (dashed).
- Statistics: compare companies, income and costs, underground panel, timeline
  with milestones, and export to a spreadsheet (CSV, in
  Documents\OpenTTD\statistics).
- Annual report, with news every 2 January.
- Minimap, new buttons: traffic, passengers, income, saturated stations and
  jams.


Artificial intelligence
-----------------------
There are ten rivals, each with its own way of playing:
- The Metro: few lines, deep and in the large towns. Where towns are small it
  starts with buses.
- Budget Buses: fills the towns with buses and grows fast.
- The Hauler: coal, oil and factories, by train and lorry.
- The Airline: joins far towns and enlarges its airports.
- The Bridge Builder: trains on viaducts, over the sea and the valleys.
- The Shark: goes where you already are, and wants every contract.
- The Connector: joins every town of the map by bus, one after another.
- The Express: one very long railway line, which keeps adding towns.
- The Intercity: direct coaches between cities far apart. It uses the roads and
  highways of anyone, yours too, and pays your tolls.
- The Toll Company: builds highways with tolls and lives from the cars. If you
  have a booth near one of its own, it charges less than you.
Every three months they review the price of their tickets, and they prefer to
stop where other companies already stop, yours too.
They adjust their buses and lorries to the people they carry: they sell those
that run half empty and replace the small ones with larger models.
They open their airports and stations to everybody, with bus stops: you can also
send your buses and aircraft there, or join your metro with a corridor.
To play against them: "My network" > "Rivals...", choose one and its difficulty,
and press "Let it play". There you can also take them out of the game and choose
how many there will be in new games (4 to 6 is a good number).
A news message tells you when they arrive at a town where you have stations.
If the game gets slow in long games, in My network > "Options of the mod" you
can limit the buses and lorries of each rival. There is no limit at first.
It includes "MetroDemo", an example AI that builds a metro. To see it: open the
console (the key left of 1) and type: start_ai MetroDemo
AIs downloaded from inside the game don't use the underground on their own.


Extra vehicles
--------------
The "newgrf" folder has trains, buses, lorries, aircraft and ships made by the
community. To use them: when creating a new game press "NewGRF Settings", add
the ones you want and generate the map.
- Trains, choose only one: Iron Horse 4 (recommended with rivals) or 2cc Trains.
- Buses, lorries and trams: Timberwolf's UK Road Vehicles 3.
- Aircraft: World Airliners Set and RAV8. Ships: Squid Ate FISH.
They replace the original vehicles. Don't add or remove them in a game you
already started, because it can damage it. Each set belongs to its authors; its
licence is inside each file.


Network games
-------------
They work, but all players must use this same version. Undo and Redo don't work
in network games. Pasting and building a plan go a few pieces at a time, so
large works take some seconds to appear.
There can be up to 100 companies; the default maximum is 15.
Only the server can change the options of the mod that are for the whole game.
There is a server for Linux with a web page to manage it: statistics, a film of
the map, options, players and savegames.


Licence
-------
OpenTTD is free software under the GNU GPL version 2 (see COPYING.md). This
modified version is too. OpenGFX belongs to its authors, under GPL version 2.
