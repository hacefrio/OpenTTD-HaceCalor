# OpenTTD Underground

**English** | [Español](README.es.md)

A modified version of [OpenTTD](https://www.openttd.org) in which you can **build under the ground at any depth**: rails, stations, signals, roads, trams and bridges, also inside mountains and under the sea. It also has toll highways, towns that grow with their transport and build skyscrapers, tenders, challenges with medals, ten rivals with a personality, statistics, and tools that make building easier.

> This is a personal project. It is not an official version of OpenTTD, and it is not submitted to the original project.

![Side cut of the underground](docs/underground/img/corte-lateral.png)

*The pictures show the game in Spanish.*

## Contents

- [How to play](#how-to-play)
- [The underground](#the-underground)
- [Building more easily](#building-more-easily)
- [Stations and passengers](#stations-and-passengers)
- [Towns that grow with their transport](#towns-that-grow-with-their-transport)
- [Roads, tolls and traffic](#roads-tolls-and-traffic)
- [Orders and lines](#orders-and-lines)
- [Signals and trains](#signals-and-trains)
- [Contracts, challenges, events and wear](#contracts-challenges-events-and-wear)
- [Statistics and maps](#statistics-and-maps)
- [Artificial intelligence and multiplayer](#artificial-intelligence-and-multiplayer)
- [Your own server and its page](#your-own-server-and-its-page)
- [Performance](#performance)
- [Extra vehicles](#extra-vehicles)
- [Compiling and testing](#compiling-and-testing)
- [Original README of OpenTTD](#openttd)

## How to play

1. Download the package `OpenTTD-Subterraneo.zip` and unpack it in any folder.
2. Open `openttd.exe`. It already includes the free OpenGFX graphics.
3. For sound, download OpenSFX from inside the game: main menu > "Online Content".

**Languages:** the game is in English, Spanish, Brazilian Portuguese, French, German, Italian, Polish, Russian, Simplified Chinese and Japanese. Choose one in "Game options". In the other languages of OpenTTD, what is new appears in English. Except for Spanish, no native speaker has reviewed the translations yet.

Saved games and settings go to `Documents\OpenTTD`, as in the normal OpenTTD. There is a short guide in [docs/underground/README.txt](docs/underground/README.txt).

### Where everything is

What is new is in the main toolbar, under the **"My network"** button (the map with three coloured lines):

![My network menu](docs/underground/img/mi-red.png)

| Where | What it has |
|---|---|
| **My network** | lines, waiting passengers, map of lines, ticket prices, connections with other companies and concessions; underground and bridges, list of works and side cut; contracts, alerts and track maintenance; rivals; challenges; options of the mod |
| **Window of each town** | growth, coverage, population and destinations |
| **Graphs** | all the graphs, the annual report and the statistics |
| **Rail, road and tram toolbars** | ramps, levels, and automatic tunnel and viaduct |
| **Help (?)** | underground tutorial |

If the game window is very narrow, the options of "My network" appear in the map menu.

**First time?** Open the help menu (?) > **"Underground tutorial"** (it is also in the underground window). It has 12 steps inside your own game: it notices what you do, and "Show me" marks the button to use.

## The underground

![Faded surface](docs/underground/img/superficie-transparente.png)

The normal rail, road and tram toolbars have the essentials: **ramps** to go up and down, the **level** you are looking at with its arrows and, in the rail toolbar, **automatic viaduct and tunnel**.

![Curved bridge at two heights](docs/underground/img/puente-curvas.png)

**Bridges with curves and several heights:** go up with a ramp and build in the air just as on the ground, with curves, diagonals, junctions and signals; the pillars appear by themselves. From the surface you can click on trains, stations and names that are up high, and choose them for orders. The ground below is shown darker, and while building, blue marks where you can build and red where you can't. Another ramp changes the height or returns to the ground.

**Signals on the bridges:** choose the signal tool and click on the track of the viaduct, or drag along it, without leaving the surface view. Tunnels, normal bridges and ramps accept signals too, [with other rules](#signals-and-trains).

Bridges cast a shadow on the ground, so you can tell how high they are. In the **Build** tab you choose the **style of your viaducts**: concrete, steel or brick.

![Steel and brick viaducts](docs/underground/img/estilos-viaducto.png)

**Highways:** in the road toolbar, **"Highway"** (key H) builds two one-way carriageways at once.
- Click on the start, on the points it should pass through, and twice on the end. If you start or end on a road, the highway is joined to it.
- The game finds the way: it makes the curves, and crosses rivers, rails and roads with bridges. Before building you see the drawing, the length and the cost.
- **"Interchange"** (key I) puts a bridge with entries and exits for both directions on a straight piece of your highway.
- With Shift you only see the cost, and everything is undone in one go.

![A highway with an interchange and a crossing over the train](docs/underground/img/autopista.png)

The **"More..."** button of those toolbars opens the **"Underground and bridges"** window, with everything else. It has four tabs: **View**, **Build**, **Copy** and **Plan**; the levels, Undo and the Tutorial are always visible.

![The underground: earth, rock and dark stone, with light next to the works](docs/underground/img/subsuelo.png)

**Levels and view**
- Every height level below the ground can be dug, from the top of the mountains down to 16 levels under the sea.
- Only what you dig takes memory: untouched rock costs nothing.
- To change level: the Up/Down buttons, **Ctrl+U** and **Ctrl+Shift+U**, or the depth bar that works like a lift (click, drag or wheel).
- Buttons "Built higher up" and "Built deeper down" jump to the levels where you have built something.
- Colours under the ground:
  - brown: earth, in the first 3 levels below the ground;
  - grey: rock, down to 8 levels;
  - dark grey: deep stone;
  - lighter: lit rock, close to your works;
  - striped: there are towns, rails or other constructions above, on the surface;
  - black: air, because there is no ground at that height;
  - red: you can't build here.
- With the mouse over a tile you see the level, what is there, how much rock is left above, and why you can't build.
- **Neighbour levels:** shows in blue what is built just above and just below.
- **Side cut:** the ground from the side, with your tunnels at their depth.
- **Faded surface:** the city is faint, and your tunnels, stations and caverns appear below it.
- Tunnels and caverns have walls and lamps, metro stations have their own look, and trains carry a light.
- **Tunnels from above:** marks on the surface where you have tunnels below.
- There is a minimap of the underground, and the camera can follow a train from one level to another.

**Building under the ground**
- Straight, curved and diagonal rails, switches, signals, depots, electric catenary and conversion of the rail type.
- Roads and trams, with their own ramps.
- Bridges inside the caverns.
- **Entrance underground:** on a hillside, the tunnel goes straight into the hill; on flat land, the entrance goes down one level.
- **Ramps** that go up or down one level following your rail or road, one after another like a staircase, also on slopes.
- **Dig out area:** drag to open a whole cavern at once.
- **Automatic tunnel and viaduct,** with entrances, ramps and rails:
  - drag from A to B for a straight one;
  - or click on several points and again on the last one: the game finds the way between them, with curves, and avoids what is in the way;
  - before building, blue shows where it goes. Ctrl makes it higher or deeper, and Shift shows the cost.
- **Elevated constructions** on pillars: rails, roads and stations.
- **Passengers on the metro platforms:** the more people wait, the more you see, so you notice which station is full.
- **Ventilation shafts:** without one nearby, steam and diesel trains, buses and lorries go at half speed.
- **Underground mines:** deposits of coal and ore hidden in the rock.
- **List of works:** all your stations, ramps, depots and shafts under the ground, sorted by level.

**Rules**
- There must be ground left above what you build.
- Between two tunnels, one above the other, one level of rock must remain.
- Under rivers and the sea you must leave one level of rock, and digging costs three times as much. 2 or 3 levels under the water there can be leaks, which cost repairs.
- Digging costs more the deeper you go, and everything underground pays upkeep each month.

## Building more easily

![Plan mode: rails and roads in blue](docs/underground/img/plan.png)

- **Copy and paste sections**, on the same level or another one:
  - it copies rails, signals, depots, roads, ramps, stations, stops and bridges;
  - **Turn** and **Mirror** buttons before pasting;
  - **preview** under the mouse: blue for what fits, red for what doesn't;
  - Shift+click shows the cost.
- **Templates:** save a section with a name and use it in any game. They are kept in `Documents\OpenTTD\templates`.
- **Undo (Ctrl+Z):** removes the last thing you built and returns 75% of what you paid.
  - A whole paste is undone in one go.
  - It remembers the last 30 actions; it doesn't work in multiplayer.
- **Redo (Ctrl+Y):** builds again what you last undid. It doesn't work in multiplayer either.
- **Plan mode:** what you build is drawn in blue and costs nothing. Then "Build plan" builds it all (Shift = see the cost), and "Erase plan" throws it away.
  - it works for rails, roads, stations, stops, depots, signals, bridges, tunnels and ramps;
  - placing the same thing again removes it, and the demolition tool erases from the plan.
- **Renew rail:** drag over an area to make worn rails like new. It can also be done [by itself, each month](#contracts-challenges-events-and-wear).

## Stations and passengers

- Train, bus and tram stations at any depth.
- **Escalators:** passengers don't like to go far down, and escalators reduce that effect.
- **Payment for each leg:** if a trip uses several vehicles or companies, each one is paid for its own leg when it drops off the passengers or cargo, according to how far it brought them and its own time. This also applies between your own vehicles. In "My network" > **"Connections with other companies"** you see how many each company brought you and how much you earned.
- **Ticket prices:** in "My network" > **"Ticket prices..."** you change what you charge, between 50% and 300% of the normal price for each tile.
  - You can set it for all your lines, by kind of transport, or line by line. The most specific one always applies.
  - If you charge less, more people come, and if you charge more, fewer. The lines of other companies between the same towns count too.
  - When several companies make the same trip, half of the passengers look only at the price; the other half pay more to arrive sooner. At a common stop, those who prefer the other company wait for it about 3 days, and then take whatever comes.
  - For each line, the window shows the cheapest rival and how many people you attract. "Beat the rival" charges 5 points less than the rival does.
  - Only passengers pay it; mail and freight keep the normal price.

![Ticket prices](docs/underground/img/precios.png)

- **Transfer:** joins two nearby stations with a corridor, on different levels or on the surface. Cargo moves from one to the other, also with automatic distribution.
- **Common stations:** with the "Private / Common" button of the station you open it to every company. They can use it with all their vehicles, extend it, and join their own stations to it with a transfer corridor, also if they are underground or on a viaduct. If you make it private again, those corridors are closed.
  - **Trains:** they can stop at any platform of a common station, whoever owns it. To get there they need their own rails, or open tracks of another company.
- **Reserved stops:** each company decides if the bus and lorry stops it builds are for everybody or only for its own vehicles, also inside a common station or the stop of a town.
  - When building, choose "Everybody" or "Only me". Change it later with the "Reserved" button of the station, or with Ctrl+click on a stop to change only that one.
  - Vehicles of other companies drive past a reserved stop, which has the colour of its owner. A town stop always keeps at least one stop for everybody.
  - You pay no fee at the stops you built, even if the station belongs to another company, and you can remove them whenever you like.
- **Common stops of the towns:** each town starts with a stop of its own on its streets, and builds more as it grows (up to 5).
  - Each one has a bus stop for passengers and a lorry stop for mail and freight.
  - Any company can send its vehicles and add bus, lorry or tram stops.
  - Nobody can close it. A part can only be removed if no vehicles of another company use it.
  - Trains and metros connect with a transfer corridor; several companies can connect to the same stop.
- **Several airports in one station:** up to 8, of any type.
  - Build one next to the station and it joins by itself; with Ctrl+click you choose which station to join.
  - Each aircraft goes to the least busy one that suits it, and jets prefer the long runways.
  - They can be removed one at a time while the others keep working.
  - They must fit in the maximum size of a station (12 tiles). To put large airports together, raise "Maximum station spread" in the settings.
- Towns count the stations below them for their rating and their growth.
- Large towns ask for a metro; the first company to build it gets a bonus.
- **Passenger destinations:** in the town window, where its people would like to go and how many you carry.

## Towns that grow with their transport

![A metropolis with skyscrapers](docs/underground/img/rascacielos.png)

Towns grow faster the better their transport is, and as they grow they change rank:

| Rank | Inhabitants | What it builds | What it asks for to grow fast |
|---|---|---|---|
| Village | fewer than 1,000 | low houses | a stop |
| Town | from 1,000 | medium buildings | more direct destinations |
| City | from 5,000 | company headquarters | more direct destinations |
| Big city | from 10,000 | apartment and glass towers | a train station |
| Metropolis | from 25,000 | lookout tower, skyscrapers and financial centre | metro or elevated trains |

- **Transport score, from 0 to 100:** it adds up the passengers carried, the towns that can be reached without changing, and the rating of the stations. Heavy jams in the centre take points away. It counts the service of all companies together.
- **Tall buildings next to the trains:** towers and skyscrapers appear in the centre and near train and metro stations. The more inhabitants, the more tall buildings.
- **Growth window:** the **"Growth"** button in the town window. It shows how far the next rank is, each part of the score, and what would help most.
- It also works in games you already started. It can be turned off in the options of the mod; then only the number of stations counts again.

![Growth window](docs/underground/img/crecimiento.png)

## Roads, tolls and traffic

![Traffic map](docs/underground/img/trafico.png)

**Towns on a grid:** in new games, the streets of all towns follow a 3x3 grid. You can change it before creating the map, with the setting "Road layout for new towns".

**Tolls**
- Toll booths are built on roads of your company (key P in the road toolbar).
- Three fees: cars, buses and lorries.
- The competition drives around expensive booths, and the town is annoyed if the fee is very high.
- Each booth has its own window and a graph of its income.

**Living from infrastructure**

You can earn money without any vehicles: you build roads, rails and stations, and the others pay to use them.

- **Fee for using stations:** each vehicle of another company pays when it stops at your common stations. A train, ship or aircraft pays more than a bus. The stops of the towns are free.
- **Concessions window:** in "My network" > **"Concessions: tolls and fees..."** you see how much each work brings in, how many use it, in how many years it pays off, and which companies pay you most. You raise or lower each fee right there.
- **Detailed finances:** tolls, the use of tracks and stations, contracts and the underground have their own line, both for what you earn and what you pay.
- **Rivals do the sums:** before using a toll road, a station or an airport of somebody else, they check if it is worth it. They also charge for theirs, and adjust the fee every three months. They don't use the rails of others yet.
- In games saved with earlier versions, the stations that were already common stay free until you set a fee.

![Detailed finances](docs/underground/img/finanzas.png)

**Traffic**
- **Private cars:** each month people travel within their town and to large or nearby towns.
  - They choose the fastest way according to the speed of the road, the jams and the tolls. A good road, bridge or tunnel that shortens the trip attracts more cars.
  - To avoid a booth with the normal fee they accept a detour of 5 to 15 tiles, depending on their hurry. The more expensive it is, the more people stay at home.
  - They appear on the roads you are looking at, also on elevated bridges and underground. They are only a drawing: in "My network" > "Options of the mod" you choose none, some or many.
- **Your roads without junctions of others:** towns no longer join their streets to the middle of company roads. In "My network" > "Options of the mod" > "Junctions on roads of companies" you choose who can do it: only the owner, other companies or everybody. The ends stay open, so leave a short stub wherever you want a connection.
- **Jams:** with a lot of traffic on a road, vehicles go slower.
- **Open tracks with a fee:** other companies can use your rails if they pay.

![Private cars on an elevated road](docs/underground/img/autos.png)

## Orders and lines

- **"Return trip"** button: 1, 2, 3 becomes 1, 2, 3, 2.
- **"Reverse"** button: turns the orders around.
- **Lines window**, in the "My network" menu:
  - **Spread:** keeps the vehicles the same distance apart;
  - **Add automatically:** buys vehicles when cargo piles up;
  - **Frequency:** "one vehicle every N days"; each month the line adds or sells vehicles to meet it.
- **Scheduled departures**, in the timetable window of a vehicle:

![Scheduled departures of a line](docs/underground/img/salidas.png)

  - choose a station in the list and use **"Departures..."** so that one vehicle leaves every N days, one at a time;
  - with **"Shift..."** you coordinate lines: they all use the same clock, so with the same interval a line with shift 2 always leaves 2 days after one with shift 0;
  - the window shows the next departures and how many vehicles are needed;
  - a vehicle that arrives a little late still leaves; if it is very late, it waits for the next departure;
  - while it waits, the vehicle occupies the platform, so it is better to have more than one.
- **Passengers waiting for each line**, in the "My network" menu or with the "Waiting" button of the lines window:

![Passengers waiting for each line](docs/underground/img/esperando.png)

  - on the left, your lines, starting with the one that has most people waiting;
  - on the right, the stops of the chosen line and how many wait for it at each one;
  - vehicles that make the same trip count as a single line;
  - those who can take any vehicle count for every line that stops there.
- **New conditional orders,** which look at the next station in the list:
  - **cargo waiting:** for example, jump to another order if there are more than 200 passengers;
  - **free platforms or stops:** to skip a full station, put before it a jump to the following order for when the free platforms are 0.

## Signals and trains

![Several trains at once on a bridge with signals](docs/underground/img/senales-puente.png)

**Signals in tunnels and on normal bridges:** they let several trains in at once, one behind another.

- With the signal tool, click on the mouth where the trains should enter. Another click changes the direction, and the removal tool takes them away.
- It also works on the ramps between levels. To change them, the tunnel or bridge must be empty.
- They are one-way. For both directions, build two.
- Leave room for a whole train after the exit: each train waits inside until its way is clear.

![Rules of a signal](docs/underground/img/reglas.png)

**Rules on signals:** they decide which trains use each track. In the signal window, press **"Rules"** and click on a signal.

- Each rule **forbids** the way, or makes the train **avoid** it if there is another reasonable one.
- It can depend on the cargo, on whether the train is empty, on its next stop, group, length or speed, or on whether it belongs to another company.
- Up to 8 for each signal, and they can be copied from one signal to another. An orange dot marks the signals with rules.
- They are useful where the train can choose another way. If you forbid the only one there is, it gets lost.

**Model train:** in the group window, "Choose model train" and click on a train. The other trains of the group change to that design when they pass through a depot, and the window shows how many are left.

**Trains longer than the platform:** double-click on a station in the orders until it says **"[loads in parts]"**. The train moves forward by itself and loads the rest of the wagons.

## Contracts, challenges, events and wear

![Contracts and events](docs/underground/img/contratos.png)

The **"Contracts and events"** window, in the "My network" menu:

- **Contracts:** towns and industries offer "deliver N of a cargo in one year", with a reward in money and a better rating. If you fail, the town is annoyed. They are different from subsidies.
- **Tenders:** now and then a town wants a **highway** or a **passenger train** to another town, and says how much it will pay at most.
  - Choose it and press "Bid...". Bids are secret: you see how many there are, but not for how much. The cheapest one wins, and your good name in the town counts for up to 10%.
  - If you win, you get 25% at once and the rest when it is finished. You have about two years, more if it is far.
  - If you don't finish in time, you return the advance and pay a 10% fine.
  - What you build is yours: you can put a toll booth on it. The progress is checked once a month.
  - The rivals bid too, and build what they win.
- **Challenges with medals:** in "My network" > **"Challenges..."** you choose a goal with a time limit, in any game. There are eight:
  - live from tolls without any vehicles;
  - bring the metro to 10 more towns;
  - build elevated stations in 8;
  - finish 3 tenders;
  - carry 150,000 passengers;
  - make a small town grow;
  - be the most valuable company;
  - earn a sum without owing anything.

  You win gold if you do it in half the time, silver in three quarters, and bronze if you just make it. The game remembers your best medal of all games.

  ![Challenges with medals](docs/underground/img/desafios.png)

- **Random events**, each with its news:
  - festivals: the town gives twice the passengers and mail;
  - tourists: 1.5 times more passengers;
  - strikes: the industry stops producing;
  - booms: the industry produces twice as much.
- **Track wear:** after many train passes, the rail slows trains to 3/4 of their speed, and later to half. "Renew rail" fixes it.
- **Track maintenance** ("My network" menu): renews the most worn rails by itself each month, from the wear you choose and without spending more than the maximum you set.
- **Alerts panel** ("My network" menu): a list of the current problems, with a click to go to each one: vehicles that are crashed, stopped, lost, old or without orders, full stations, lines that lose money, worn rails and contracts about to expire.
- **Smart alerts:**
  - a vehicle stopped for 20 days;
  - a station with a lot of cargo waiting;
  - a line that loses money 3 months in a row;
  - very worn rails;
  - a contract about to expire.

Events, wear, alerts and the new town stops can be turned off in "My network" > **"Options of the mod"**.

**Longer years:** in that same window, "Length of a year" makes the calendar 2, 4 or 8 times slower, or stops it. New models arrive later and vehicles age more slowly. Income and costs keep their normal pace, so the finances of the company show years further ahead than the calendar.

## Statistics and maps

![Map of lines](docs/underground/img/metro.png)

- **Map of lines:** a plan of all your lines in colours, with their stations, made by itself.
  - "Diagram" arranges it like a metro plan; when it is off, it shows the real positions;
  - each line goes around the stations where it doesn't stop, and those that share the way run side by side;
  - the wheel zooms and the right button moves the map;
  - leave the mouse on a station to see its lines;
  - click on a station to go there, click on a line to highlight it.

![Graphs](docs/underground/img/graficos.png)

- **Map over the whole screen:** zoom out with the wheel beyond the maximum, or choose it in the map menu. When you zoom in or double-click, you go to that place.
- **Clearer graphs,** both those of the mod and the original ones:
  - **Style:** lines, smooth lines, areas, bars or pie.
  - **Exact values:** they appear when the mouse is over the graph.
  - **Zoom:** with the wheel. Ctrl and the wheel move forward or back in time, and a double-click shows everything again.
  - **Compare:** shows the last 12 periods over the 12 before them.
- **New graphs:**
  - population (of the map and of each town);
  - profit of each line;
  - traffic of each toll booth.
- **Statistics window:**
  - compare companies;
  - income and costs (where the money comes from and where it goes);
  - underground panel by level;
  - timeline with milestones;
  - how full the vehicles are.
- **Annual report**, with news every 2 January.
- **Export to a spreadsheet (CSV):** population, companies, lines, stations, income and milestones. The files go to `Documents\OpenTTD\statistics`.
- **New modes of the minimap:**
  - road traffic;
  - passengers;
  - income by station;
  - saturated stations;
  - jams of trains and road vehicles.

## Artificial intelligence and multiplayer

**Ten rivals with a personality.** Each one has its name, president, colour and way of playing:

| Rival | How it plays |
|---|---|
| **The Metro** | few lines, deep and in the large towns; where towns are small it starts with buses |
| **Budget Buses** | fills the towns with buses and grows fast |
| **The Hauler** | coal, oil and factories, by train and lorry; no passengers |
| **The Airline** | joins far towns by air and enlarges its airports |
| **The Bridge Builder** | trains on viaducts, over the sea and the valleys |
| **The Shark** | goes where you already are, and wants every contract |
| **The Connector** | joins every town of the map by bus, one after another |
| **The Express** | very long railway lines on the surface: a single one that keeps adding towns |
| **The Intercity** | direct coaches between cities far apart, over the roads and highways of anyone |
| **The Toll Company** | highways and bridges with tolls; it lives from cars and from the buses of the others |

![Rivals window](docs/underground/img/rivales.png)

- **How to play against them:** in "My network" > **"Rivals..."** you choose the character and the difficulty, and press "Let it play". There you can also see how much each company is worth, or take it out of the game.
- **In new games:** choose in that window how many rivals you want. Each one will be a different character while there are any left.
- **Names:** you see them in the language you chose, also in games you already started.
- **Prices:** each one charges in its own way and reviews its tickets every three months, according to the people waiting and what the others charge. The Shark tries to charge less than the cheapest one.
- **Connections:** they prefer the stops where other companies already stop, yours too, to exchange passengers.
- **Long-distance buses:** The Intercity, and now and then Budget Buses, The Shark and The Connector, join towns between 90 and 350 tiles apart. They use the roads that already exist, your highways too, and pay your tolls if it is worth it. If there is no way, they build it from town to town.
- **Tolls that compete:** The Toll Company builds where many cars would save time, and only if the work pays off in about 12 years. Every three months it adjusts its tolls, and if one of your booths is nearby it charges less than you, but never below 60% of the normal toll. In highway tenders it bids almost at cost, because it earns from the cars later.
- **They look after their money:** they count what it costs to maintain each tunnel or viaduct before opening another one, and if they are about to go bankrupt they close the line that loses most.
- **Fewer and larger buses:** they buy another bus only if the ones they have are full, sell those that run half empty, and replace the small ones when a larger model comes out. They move the same people with fewer vehicles.
- **Vehicle limit:** in "Options of the mod" you can choose how many buses and lorries each rival has at most. There is no limit at first. With one, they sell those that earn least; it helps if the game gets slow in long games.
- **Interchange stations:** they open their airports and their train, metro and viaduct stations to everybody. They join them to the town stop with a corridor or, if it is far, build stops there and run buses to the centre. Other rivals send their buses there, share airports, and add stops where buses queue up. You can use them too.
- **News:** the game tells you when a rival opens an important line, and always when it arrives at a town or industry where you have stations.

![Open airport with buses of three companies](docs/underground/img/intercambio.png)

- They are all the same AI, **MetroRival**. It can also be started from the console: `start_ai MetroRival personality=6,difficulty=3`.
- AIs can use the underground through the script API. It includes **MetroDemo**, an example AI that builds a metro: open the console (the key left of 1) and type `start_ai MetroDemo`.
- Network games work if everybody uses this same version. Pasting and building a plan go a few pieces at a time, so large works take some seconds to appear.
- **Up to 100 companies** in a game, counting computer players (the original game allows 15). The default maximum is still 15; change it when you create the server, on its page, or in the settings of the competitors. From 17 companies on colours are repeated and the second colour tells them apart. Old savegames open without problems, but a game saved with this version does not open in earlier ones.
- In a network game, only the server can change the options of the mod that are for the whole game. Players see them locked; those that are only for their own screen stay theirs.

## Your own server and its page

The mod can also be compiled for Linux as a server without windows, and has a web page (the "backoffice") to manage it. It is in English and Spanish and works on a phone.

![Page of the server: timelapse of the map](docs/underground/img/backoffice.png)

- **Summary:** whether it runs, game date, connected players, companies, milestones and server load.
- **Statistics:** charts of value, money, profit and vehicles of every company, population, the lines that earn most and the biggest towns.
- **Timelapse:** the game keeps a picture of the whole map every month. It plays like a film, with zoom and town names, and can be downloaded as a video.
- **Mod options:** the only place to change them on a dedicated server. Also the maximum of companies and players.
- **Manage:** pause, save, send messages, kick or ban, go back to a savegame and start a new game. It keeps a list of who did what.

How it works: the game and the page exchange files in the folder `backoffice` of the server, without opening any port. The page only needs Python 3, and asks for a user and password. It is a single program: [docs/underground/backoffice](docs/underground/backoffice).

To install it on a VPS with Ubuntu 24.04, follow [docs/underground/server/README.txt](docs/underground/server/README.txt). The package is made with [build.sh](docs/underground/server/build.sh).

## Performance

In long games with many rivals, each step of the game uses about 40% less processor than before. This was measured in three real games with 14 rivals, one of them with the extra vehicles. Nothing was taken out of the game.

**When fast-forwarding**, the game runs about 50% faster. When it can't reach the speed you asked for, it draws at least 30 images per second and uses the time left to simulate. At normal speed nothing changes, unless the PC can't keep up.

With extra vehicles, the drawing of each wagon is remembered and only worked out again when something that affects it changes, such as its cargo, direction or colours.

Games with extra vehicles also open faster, because their files are read in large blocks.

If it is still slow, what helps most is playing with 6 to 8 rivals, setting the limit of buses and lorries for each rival, and reducing the smoke of the vehicles in the game options.

## Extra vehicles

The game accepts the same vehicles (NewGRF) as OpenTTD and JGR. The package includes these sets, tested with the tunnels, the elevated bridges and the rivals:

| Set | What it adds | Licence |
|---|---|---|
| **Iron Horse 4** | trains from 1860 to 2020, high speed, metro and narrow gauge | GPL v2 |
| **2cc Trains In NML (Revival)** | trains of the whole world; an alternative to Iron Horse | GPL v3 |
| **Timberwolf's UK Road Vehicles 3** | buses, lorries and trams | CC BY-SA 3.0 |
| **World Airliners Set** and **RAV8** | aircraft of many times and airlines | GPL v3 and GPL v2 |
| **Squid Ate FISH** | ships | GPL v2 |

- **To use them:** when creating a new game press "NewGRF Settings", add the ones you want and generate the map. There are more sets in "Online Content", in the main menu.
- **They replace the original vehicles** of the same type.
- **Choose only one train set.** With Iron Horse the rivals build more trains, because the engines cost less.
- **Don't change them in a game you already started:** it can damage it.

## Compiling and testing

It is compiled like OpenTTD (see [COMPILING.md](./COMPILING.md)). On Windows, Visual Studio Build Tools 2022, CMake and vcpkg were used:

```
cmake --build build --config RelWithDebInfo --target openttd
```

The game has an automatic test that is started from the console with `underground_test <scenario>`. Each scenario builds and checks a part of the mod:
- `route`, `levels`, `deep`, `slopes`, `road`, `bridge`, `midramp`, `autotunnel`, `viaduct`, `curvebridge`: underground, ramps and tunnels;
- `copypaste`, `features`: building, plan, undo, contracts, frequency, track renewal, alerts, map of lines and tutorial;
- `toll`, `transfer`, `mine`, `sharedtracks`, `gameplay`: tolls, fees and reserved stops, corridors, mines and rules of the game;
- `demolish`, `stress`, `ai`, `verify`: demolition, heavy load, AI and saving;
- `autoroute`: tunnels and viaducts with curves, preview and redo;
- `platforms`: trains of two companies at the same platform of a common station;
- `engines`: how many vehicles are for sale with the active NewGRFs;
- `townstops`, `rival`, `rivals`: common stops of the towns, reserved stops, payment for each leg, ticket prices, and the rival AI and its ten characters playing several years;
- `towngrowth`, `townyears`: ranks, transport score, tall buildings and population over the years;
- `highway`, `tenders`, `challenges`: highways and interchanges, tenders and challenges;
- `orders`, `departures`, `parts`, `signalrules`, `tunnelsignals`, `airports`: orders, scheduled departures, loading in parts, signals and several airports.

There are three more tests, with their own commands:
- `ug_windows <rounds> <seed>`: opens the windows of the mod and clicks in them while it sells vehicles, deletes stations and removes companies;
- `ug_speed <vehicles>`: measures how long the windows and calculations take in a large game;
- `ug_netplay <n>`: uses the new functions as a player connected to a server.

To check that no translation is missing or malformed: `python .github/check-translations.py`. The texts of the mod are translated in `src/lang` of this repository, not in the online translation tool of OpenTTD.

---

# OpenTTD

## Table of contents

- 1.0) [About](#10-about)
    - 1.1) [Downloading OpenTTD](#11-downloading-openttd)
    - 1.2) [OpenTTD gameplay manual](#12-openttd-gameplay-manual)
    - 1.3) [Supported platforms](#13-supported-platforms)
    - 1.4) [Installing and running OpenTTD](#14-installing-and-running-openttd)
    - 1.5) [Add-on content / mods](#15-add-on-content--mods)
    - 1.6) [OpenTTD directories](#16-openttd-directories)
    - 1.7) [Compiling OpenTTD](#17-compiling-openttd)
- 2.0) [Contact and community](#20-contact-and-community)
    - 2.1) [Multiplayer games](#21-multiplayer-games)
    - 2.2) [Contributing to OpenTTD](#22-contributing-to-openttd)
    - 2.3) [Reporting bugs](#23-reporting-bugs)
    - 2.4) [Translating](#24-translating)
- 3.0) [Licensing](#30-licensing)
- 4.0) [Credits](#40-credits)

## 1.0) About

OpenTTD is a transport simulation game based upon the popular game Transport Tycoon Deluxe, written by Chris Sawyer.
It attempts to mimic the original game as closely as possible while extending it with new features.

OpenTTD is licensed under the GNU General Public License version 2.0, but includes some 3rd party software under different licenses.
See the section ["Licensing"](#30-licensing) below for details.

## 1.1) Downloading OpenTTD

OpenTTD can be downloaded for free from the [official OpenTTD website](https://www.openttd.org/).

Both 'stable' and 'nightly' versions are available for download:

- most people should choose the 'stable' version, as this has been more extensively tested
- the 'nightly' version includes the latest changes and features, but may sometimes be less reliable

OpenTTD is also available on [Steam](https://store.steampowered.com/app/1536610/OpenTTD/), [GOG.com](https://www.gog.com/game/openttd), and the [Microsoft Store](https://www.microsoft.com/p/openttd-official/9ncjg5rvrr1c). On some platforms OpenTTD will be available via your OS package manager or a similar service.

## 1.2) OpenTTD gameplay manual

OpenTTD has a [community-maintained wiki](https://wiki.openttd.org/), including a gameplay manual and tips.

## 1.3) Supported platforms

OpenTTD has been ported to several platforms and operating systems.

The currently supported platforms are:

- Linux (SDL (OpenGL and non-OpenGL))
- macOS (universal) (Cocoa)
- Windows (Win32 GDI / OpenGL)

Other platforms may also work (in particular various BSD systems), but we don't actively test or maintain these.

### 1.3.1) Legacy support

Platforms, languages and compilers change.
We'll keep support going on old platforms as long as someone is interested in supporting them, except where it means the project can't move forward to keep up with language and compiler features.

We guarantee that every revision of OpenTTD will be able to load savegames from every older revision (excepting where the savegame is corrupt).
Please report a bug if you find a save that doesn't load.

## 1.4) Installing and running OpenTTD

OpenTTD is usually straightforward to install, but for more help the wiki [includes an installation guide](https://wiki.openttd.org/en/Manual/Installation).

OpenTTD needs some additional graphics and sound files to run.

For some platforms these will be downloaded during the installation process if required.

For some platforms, you will need to refer to [the installation guide](https://wiki.openttd.org/en/Manual/Installation).

### 1.4.1) Free graphics and sound files

The free data files, split into OpenGFX for graphics, OpenSFX for sounds and
OpenMSX for music can be found at:

- [OpenGFX](https://www.openttd.org/downloads/opengfx-releases/latest)
- [OpenSFX](https://www.openttd.org/downloads/opensfx-releases/latest)
- [OpenMSX](https://www.openttd.org/downloads/openmsx-releases/latest)

Please follow the readme of these packages about the installation procedure.
The Windows installer can optionally download and install these packages.

### 1.4.2) Original Transport Tycoon Deluxe graphics and sound files

If you want to play with the original Transport Tycoon Deluxe data files you have to copy the data files from the CD-ROM into the baseset/ directory.
It does not matter whether you copy them from the DOS or Windows version of Transport Tycoon Deluxe.
The Windows install can optionally copy these files.

You need to copy the following files:
- sample.cat
- trg1r.grf or TRG1.GRF
- trgcr.grf or TRGC.GRF
- trghr.grf or TRGH.GRF
- trgir.grf or TRGI.GRF
- trgtr.grf or TRGT.GRF

### 1.4.3) Original Transport Tycoon Deluxe music

If you want the Transport Tycoon Deluxe music, copy the appropriate files from the original game into the baseset folder.
- TTD for Windows: All files in the gm/ folder (gm_tt00.gm up to gm_tt21.gm)
- TTD for DOS: The GM.CAT file
- Transport Tycoon Original: The GM.CAT file, but rename it to GM-TTO.CAT

## 1.5) Add-on content / mods

OpenTTD features multiple types of add-on content, which modify gameplay in different ways.

Most types of add-on content can be downloaded within OpenTTD via the 'Check Online Content' button in the main menu.

Add-on content can also be installed manually, but that's more complicated; the [OpenTTD wiki](https://wiki.openttd.org/) may offer help with that, or the [OpenTTD directory structure guide](./docs/directory_structure.md).

### 1.5.1) Social Integration

OpenTTD has the ability to load plugins to integrate with Social Platforms like Steam, Discord, etc.

To enable such integration, the plugin for the specific platform has to be downloaded and stored in the `social_integration` folder.

See [OpenTTD's website](https://www.openttd.org), under Downloads, for what plugins are available.

### 1.6) OpenTTD directories

OpenTTD uses its own directory structure to store game data, add-on content etc.

For more information, see the [directory structure guide](./docs/directory_structure.md).

### 1.7) Compiling OpenTTD

If you want to compile OpenTTD from source, instructions can be found in [COMPILING.md](./COMPILING.md).

## 2.0) Contact and Community

'Official' channels

- [OpenTTD website](https://www.openttd.org)
- [OpenTTD official Discord](https://discord.gg/openttd)
- IRC chat using #openttd on irc.oftc.net [more info about our irc channel](https://wiki.openttd.org/en/Development/IRC%20channel)
- [OpenTTD on Github](https://github.com/OpenTTD/) for code repositories and for reporting issues
- [forum.openttd.org](https://forum.openttd.org/) - the primary community forum site for discussing OpenTTD and related games
- [OpenTTD wiki](https://wiki.openttd.org/) community-maintained wiki, including topics like gameplay guide, detailed explanation of some game mechanics, how to use add-on content (mods) and much more

'Unofficial' channels

- the OpenTTD wiki has a [page listing OpenTTD communities](https://wiki.openttd.org/en/Community/Community) including some in languages other than English


### 2.1) Multiplayer games

You can play OpenTTD with others, either cooperatively or competitively.

See the [multiplayer documentation](./docs/multiplayer.md) for more details.

### 2.2) Contributing to OpenTTD

We welcome contributors to OpenTTD.  More information for contributors can be found in [CONTRIBUTING.md](./CONTRIBUTING.md)

### 2.3) Reporting bugs

Good bug reports are very helpful.  We have a [guide to reporting bugs](./CONTRIBUTING.md#bug-reports) to help with this.

Desyncs in multiplayer are complex to debug and report (some software development skils are required).
Instructions can be found in [debugging and reporting desyncs](./docs/debugging_desyncs.md).

### 2.4) Translating

OpenTTD is translated into many languages.  Translations are added and updated via the [online translation tool](https://translator.openttd.org).

## 3.0) Licensing

OpenTTD is licensed under the GNU General Public License version 2.0.
For the complete license text, see the file '[COPYING.md](./COPYING.md)'.
This license applies to all files in this distribution, except as noted below.

The squirrel implementation in `src/3rdparty/squirrel` is licensed under the Zlib license.
See `src/3rdparty/squirrel/COPYRIGHT` for the complete license text.

The md5 implementation in `src/3rdparty/md5` is licensed under the Zlib license.
See the comments in the source files in `src/3rdparty/md5` for the complete license text.

The fmt implementation in `src/3rdparty/fmt` is licensed under the MIT license.
See `src/3rdparty/fmt/LICENSE.rst` for the complete license text.

The nlohmann json implementation in `src/3rdparty/nlohmann` is licensed under the MIT license.
See `src/3rdparty/nlohmann/LICENSE.MIT` for the complete license text.

The OpenGL API in `src/3rdparty/opengl` is licensed under the MIT license.
See `src/3rdparty/opengl/khrplatform.h` for the complete license text.

The catch2 implementation in `src/3rdparty/catch2` is licensed under the Boost Software License, Version 1.0.
See `src/3rdparty/catch2/LICENSE.txt` for the complete license text.

The icu scriptrun implementation in `src/3rdparty/icu` is licensed under the Unicode license.
See `src/3rdparty/icu/LICENSE` for the complete license text.

The monocypher implementation in `src/3rdparty/monocypher` is licensed under the 2-clause BSD and CC-0 license.
See `src/3rdparty/monocypher/LICENSE.md` for the complete license text.

The OpenTTD Social Integration API in `src/3rdparty/openttd_social_integration_api` is licensed under the MIT license.
See `src/3rdparty/openttd_social_integration_api/LICENSE` for the complete license text.

The atomic datatype support detection in `cmake/3rdparty/llvm/CheckAtomic.cmake` is licensed under the Apache 2.0 license.
See `cmake/3rdparty/llvm/LICENSE.txt` for the complete license text.

## 4.0) Credits

See [CREDITS.md](./CREDITS.md)
