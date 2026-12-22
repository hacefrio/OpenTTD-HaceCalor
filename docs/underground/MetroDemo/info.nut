/* Metro de ejemplo: una IA que construye una línea de metro bajo un pueblo. */
class MetroDemo extends AIInfo {
	function GetAuthor()      { return "Mod subterráneo"; }
	function GetName()        { return "MetroDemo"; }
	function GetDescription() { return "IA de ejemplo: construye una rampa en una ladera junto a un pueblo, una estación subterránea debajo del pueblo y un tren entre la superficie y el subsuelo."; }
	function UseAsRandomAI()  { return false; } // Solo es un ejemplo: no sirve como rival.
	function GetVersion()     { return 1; }
	function GetDate()        { return "2026-12-20"; }
	function CreateInstance() { return "MetroDemo"; }
	function GetShortName()   { return "MTRO"; }
	function GetAPIVersion()  { return "17"; }
}

RegisterAI(MetroDemo());
