// Essai .NET Framework (csc) et .NET 8 (dotnet build, memes sources) : console, fichiers, culture, fils, LINQ. Sortie comparee au vrai Windows.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Xml.Linq;

class P {
	static int Main(string[] args) {
		Console.OutputEncoding = new UTF8Encoding(false);
		Console.WriteLine("Bonjour, été {0}", 2026);
		Console.WriteLine("arguments : " + string.Join("|", args));
		var l = Enumerable.Range(1, 10).Select(i => i * i).ToList();
		Console.WriteLine("somme des carres : " + l.Sum());
		var d = new Dictionary<string, int>();
		foreach (var m in "un deux un trois un deux".Split(' ')) { int n; d.TryGetValue(m, out n); d[m] = n + 1; }
		Console.WriteLine(string.Join(", ", d.OrderByDescending(k => k.Value).Select(k => k.Key + "=" + k.Value)));
		var fr = CultureInfo.GetCultureInfo("fr-FR");
		var t = new DateTime(2026, 12, 25, 14, 5, 9);
		Console.WriteLine(t.ToString("dddd d MMMM yyyy HH:mm:ss", fr));
		Console.WriteLine(1234567.891.ToString("N2", CultureInfo.InvariantCulture));
		Console.WriteLine(Regex.Replace("a1b22c333", "[0-9]+", "<$0>"));
		string dir = Path.Combine(Path.GetTempPath(), "essai-dotnet");
		Directory.CreateDirectory(dir);
		string f = Path.Combine(dir, "notes.txt");
		File.WriteAllLines(f, new[] { "ligne 1", "ligne 2 é" }, Encoding.UTF8);
		Console.WriteLine("lu : " + string.Join(" / ", File.ReadAllLines(f)));
		Console.WriteLine("octets : " + new FileInfo(f).Length + ", fins de ligne : " + Environment.NewLine.Length);
		File.Delete(f); Directory.Delete(dir);
		int total = 0;
		var fils = Enumerable.Range(0, 4).Select(i => new Thread(() => { for (int k = 0; k < 10000; k++) Interlocked.Increment(ref total); })).ToList();
		fils.ForEach(x => x.Start()); fils.ForEach(x => x.Join());
		Console.WriteLine("fils : " + total);
		var x2 = new XElement("a", new XAttribute("n", 3), new XElement("b", "texte"));
		Console.WriteLine(x2.ToString(SaveOptions.DisableFormatting));
		try { int z = 0; Console.WriteLine(1 / z); } catch (DivideByZeroException) { Console.WriteLine("division par zero rattrapee"); }
		string s = Console.ReadLine();
		Console.WriteLine("entree : " + (s ?? "(rien)"));
		return args.Length > 0 && args[0] == "code" ? 3 : 0;
	}
}
