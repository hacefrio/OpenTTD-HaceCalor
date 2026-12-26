/* Rival para el mod subterráneo: buses entre paraderos comunes, metros, viaductos y contratos. */
class MetroRival extends AIInfo {
	function GetAuthor()      { return "Underground mod"; }
	function GetName()        { return "MetroRival"; }
	function GetDescription() { return "Rivals with a personality: The Metro, Budget Buses, The Hauler, The Airline, The Bridge Builder, The Shark, The Connector, The Express, The Intercity and The Toll Company. Each builds in its own way."; }
	function GetVersion()     { return 14; }
	function MinVersionToLoad() { return 1; }
	function GetDate()        { return "2026-12-26"; }
	function CreateInstance() { return "MetroRival"; }
	function GetShortName()   { return "MRIV"; }
	function GetAPIVersion()  { return "17"; }
	function GetSettings()
	{
		AddSetting({ name = "difficulty", description = "Difficulty", min_value = 1, max_value = 3, default_value = 2, flags = CONFIG_NONE, step_size = 1 });
		AddLabels("difficulty", { _1 = "Easy: grows slowly, no contracts or viaducts", _2 = "Normal", _3 = "Hard: grows fast and wants every contract" });
		AddSetting({ name = "personality", description = "Character", min_value = 0, max_value = 11, default_value = 0, flags = CONFIG_NONE, step_size = 1 });
		AddLabels("personality", { _0 = "One that is not playing", _1 = "The Metro", _2 = "Budget Buses", _3 = "The Hauler", _4 = "The Airline", _5 = "The Bridge Builder", _6 = "The Shark", _7 = "Metro Rival: a bit of everything", _8 = "The Connector", _9 = "The Express", _10 = "The Intercity", _11 = "The Toll Company" });
		AddSetting({ name = "max_lines", description = "Most lines", min_value = 2, max_value = 60, default_value = 30, flags = CONFIG_NONE, step_size = 1 });
	}
}

RegisterAI(MetroRival());
