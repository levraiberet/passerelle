// .NET 8 : taches asynchrones, minuterie, serveur HTTP local et client, JSON, flux, LINQ, chiffrement.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;

class Fiche { public string Nom { get; set; } public int Age { get; set; } public List<string> Mots { get; set; } }
class P {
	static async Task Main() {
		var t = await Task.WhenAll(Enumerable.Range(1, 8).Select(async i => { await Task.Delay(10 * i); return i * i; }));
		Console.WriteLine("taches : " + t.Sum());
		int tics = 0;
		var fini = new TaskCompletionSource<bool>();
		using (var m = new Timer(_ => { if (Interlocked.Increment(ref tics) == 5) fini.TrySetResult(true); }, null, 0, 10)) await fini.Task;
		Console.WriteLine("minuterie : 5");
		var json = JsonSerializer.Serialize(new Fiche { Nom = "Béret", Age = 3, Mots = new List<string> { "a", "é" } });
		Console.WriteLine(json);
		Console.WriteLine("relu : " + JsonSerializer.Deserialize<Fiche>(json).Mots[1]);
		var l = new HttpListener();
		l.Prefixes.Add("http://127.0.0.1:47813/");
		l.Start();
		var serveur = Task.Run(async () => {
			var c = await l.GetContextAsync();
			var b = Encoding.UTF8.GetBytes(json);
			c.Response.OutputStream.Write(b, 0, b.Length);
			c.Response.Close();
		});
		using (var h = new HttpClient()) Console.WriteLine("http : " + (await h.GetStringAsync("http://127.0.0.1:47813/")).Length);
		await serveur;
		l.Stop();
		var zip = Path.Combine(Path.GetTempPath(), "essai.gz");
		using (var f = new GZipStream(File.Create(zip), CompressionMode.Compress)) await f.WriteAsync(new byte[100000]);
		using (var f = new GZipStream(File.OpenRead(zip), CompressionMode.Decompress)) { var s = new MemoryStream(); await f.CopyToAsync(s); Console.WriteLine("gzip : " + s.Length); }
		File.Delete(zip);
		Console.WriteLine("sha256 : " + Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes("beret"))).Substring(0, 16));
	}
}
