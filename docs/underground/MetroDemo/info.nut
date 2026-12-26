/* Metro de ejemplo: una IA que construye una línea de metro bajo un pueblo. */
class MetroDemo extends AIInfo {
	function GetAuthor()      { return "Underground mod"; }
	function GetName()        { return "MetroDemo"; }
	function GetDescription() { return "Example AI: builds a ramp into a slope next to a town, an underground station below the town, and a train between the surface and the underground."; }
	function UseAsRandomAI()  { return false; } // Solo es un ejemplo: no sirve como rival.
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-12-20"; }
	function CreateInstance() { return "MetroDemo"; }
	function GetShortName()   { return "MTRO"; }
	function GetAPIVersion()  { return "17"; }
}

RegisterAI(MetroDemo());
