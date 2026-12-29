// Registre : ecrire, relire, enumerer, effacer (HKCU).
using System;
using Microsoft.Win32;

class P {
	static void Main() {
		using (var k = Registry.CurrentUser.CreateSubKey(@"Software\BeretEssai")) {
			k.SetValue("nom", "Béret"); k.SetValue("compte", 42, RegistryValueKind.DWord);
		}
		using (var k = Registry.CurrentUser.OpenSubKey(@"software\beretessai")) {
			Console.WriteLine(k.GetValue("nom") + " " + ((int)k.GetValue("compte") + 1) + " " + k.GetValue("absent", "defaut"));
		}
		Console.WriteLine(Registry.GetValue(@"HKEY_CURRENT_USER\Software\BeretEssai", "nom", "rien"));
		Registry.CurrentUser.DeleteSubKeyTree(@"Software\BeretEssai");
		Console.WriteLine(Registry.CurrentUser.OpenSubKey(@"Software\BeretEssai") == null);
	}
}
