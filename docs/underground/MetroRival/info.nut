/* Rival para el mod subterráneo: buses entre paraderos comunes, metros, viaductos y contratos. */
class MetroRival extends AIInfo {
	function GetAuthor()      { return "Mod subterráneo"; }
	function GetName()        { return "MetroRival"; }
	function GetDescription() { return "Rival que usa el subsuelo: une los paraderos comunes de los pueblos con buses, construye metros debajo de ellos o en viaductos, compite por los contratos, agrega vehículos cuando gana y cierra las líneas que pierden."; }
	function GetVersion()     { return 2; }
	function MinVersionToLoad() { return 1; }
	function GetDate()        { return "2026-12-22"; }
	function CreateInstance() { return "MetroRival"; }
	function GetShortName()   { return "MRIV"; }
	function GetAPIVersion()  { return "17"; }
	function GetSettings()
	{
		AddSetting({ name = "difficulty", description = "Dificultad", min_value = 1, max_value = 3, default_value = 2, flags = CONFIG_NONE, step_size = 1 });
		AddLabels("difficulty", { _1 = "Fácil: crece lento, sin contratos ni viaductos", _2 = "Normal", _3 = "Difícil: crece rápido y busca todos los contratos" });
		AddSetting({ name = "max_lines", description = "Líneas como máximo", min_value = 2, max_value = 60, default_value = 30, flags = CONFIG_NONE, step_size = 1 });
	}
}

RegisterAI(MetroRival());
