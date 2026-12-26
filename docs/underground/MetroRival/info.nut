/* Rival para el mod subterráneo: buses entre paraderos comunes, metros, viaductos y contratos. */
class MetroRival extends AIInfo {
	function GetAuthor()      { return "Mod subterráneo"; }
	function GetName()        { return "MetroRival"; }
	function GetDescription() { return "Rivales con personalidad: El Metro, Buses Baratos, El Carguero, La Aerolínea, El Puentero, El Tiburón, La Conectora, El Expreso, El Interurbano y El Concesionario. Cada uno construye a su manera."; }
	function GetVersion()     { return 13; }
	function MinVersionToLoad() { return 1; }
	function GetDate()        { return "2026-12-25"; }
	function CreateInstance() { return "MetroRival"; }
	function GetShortName()   { return "MRIV"; }
	function GetAPIVersion()  { return "17"; }
	function GetSettings()
	{
		AddSetting({ name = "difficulty", description = "Dificultad", min_value = 1, max_value = 3, default_value = 2, flags = CONFIG_NONE, step_size = 1 });
		AddLabels("difficulty", { _1 = "Fácil: crece lento, sin contratos ni viaductos", _2 = "Normal", _3 = "Difícil: crece rápido y busca todos los contratos" });
		AddSetting({ name = "personality", description = "Personaje", min_value = 0, max_value = 11, default_value = 0, flags = CONFIG_NONE, step_size = 1 });
		AddLabels("personality", { _0 = "Uno que no esté jugando", _1 = "El Metro", _2 = "Buses Baratos", _3 = "El Carguero", _4 = "La Aerolínea", _5 = "El Puentero", _6 = "El Tiburón", _7 = "Metro Rival: de todo un poco", _8 = "La Conectora", _9 = "El Expreso", _10 = "El Interurbano", _11 = "El Concesionario" });
		AddSetting({ name = "max_lines", description = "Líneas como máximo", min_value = 2, max_value = 60, default_value = 30, flags = CONFIG_NONE, step_size = 1 });
	}
}

RegisterAI(MetroRival());
