// Chemins a la Windows (C:\, barres obliques inverses, majuscules, variables, dossiers speciaux) : doit afficher la
// meme chose que sur le vrai Windows. Une chaine qui n'est pas un chemin ne doit pas changer.
using System;
using System.IO;
using System.Text.RegularExpressions;

class P {
	static int Main() {
		string tmp = Environment.GetEnvironmentVariable("TEMP");
		string d = tmp + "\\beret-essai\\Sous";
		Directory.CreateDirectory(d);
		File.WriteAllText(d + "\\Note.TXT", "un");
		Console.WriteLine("lu : " + File.ReadAllText(tmp + "\\beret-essai\\sous\\note.txt"));
		Console.WriteLine("existe : " + File.Exists(Path.Combine(d, "note.txt")));
		Console.WriteLine("relatif : " + Relatif(d));
		foreach (var f in Directory.GetFiles(tmp + "\\beret-essai", "*.txt", SearchOption.AllDirectories)) Console.WriteLine("trouve : " + Path.GetFileName(f));
		File.Move(d + "\\Note.TXT", d + "\\autre.txt");
		File.Copy(d + "\\autre.txt", d + "\\copie.txt", true);
		Console.WriteLine("apres : " + File.Exists(d + "\\copie.txt") + " " + File.Exists(d + "\\note.txt"));
		string variables = Environment.ExpandEnvironmentVariables("%APPDATA%\\MonAppli");
		Directory.CreateDirectory(variables);
		File.WriteAllText(variables + "\\reglages.ini", "a=1");
		var appdata = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
		Console.WriteLine("appdata : " + File.ReadAllText(Path.Combine(appdata, "MonAppli", "reglages.ini")));
		File.WriteAllText(@"C:\Users\Public\essai.txt", "public");
		Console.WriteLine("c: : " + File.ReadAllText("c:\\users\\public\\ESSAI.txt"));
		// pas des chemins : inchanges
		Console.WriteLine(Regex.Replace("a1b2", "\\d", "#") + " \\n C:\\x " + "a\\b".Length);
		File.Delete(@"C:\Users\Public\essai.txt");
		Directory.Delete(variables, true);
		Directory.Delete(tmp + "\\beret-essai", true);
		return 0;
	}
	static string Relatif(string d) {
		var avant = Environment.CurrentDirectory;
		Environment.CurrentDirectory = d;
		var t = File.ReadAllText(".\\NOTE.txt");
		Environment.CurrentDirectory = avant;
		return t;
	}
}
