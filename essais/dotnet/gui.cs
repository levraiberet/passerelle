// WinForms : controles varies, boites de message et de fichiers, deuxieme fenetre, minuterie, tache asynchrone,
// question « enregistrer ? » a la fermeture, et un bouton qui bloque le programme (arret force).
using System;
using System.Drawing;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

class F : Form {
	TextBox nom = new TextBox { Left = 90, Top = 36, Width = 200, Text = "Béret" };
	ListBox liste = new ListBox { Left = 16, Top = 100, Width = 274, Height = 80 };
	Label heure = new Label { Left = 16, Top = 250, Width = 300 };
	ProgressBar avance = new ProgressBar { Left = 16, Top = 222, Width = 274 };
	bool modifie;
	int tics;
	Button Bouton(string t, int x, int y, EventHandler e) {
		var b = new Button { Left = x, Top = y, Width = 88, Text = t };
		b.Click += e; Controls.Add(b); return b;
	}
	F() {
		Text = "Essai WinForms";
		ClientSize = new Size(420, 280);
		var menu = new MenuStrip();
		var fichier = new ToolStripMenuItem("&Fichier");
		fichier.DropDownItems.Add("Ouvrir...", null, (s, e) => { var d = new OpenFileDialog(); if (d.ShowDialog(this) == DialogResult.OK) liste.Items.Add(Path.GetFileName(d.FileName)); });
		fichier.DropDownItems.Add("Quitter", null, (s, e) => Close());
		menu.Items.Add(fichier);
		Controls.Add(menu);
		Controls.Add(new Label { Left = 16, Top = 40, Width = 70, Text = "Nom :" });
		Controls.Add(nom);
		nom.TextChanged += (s, e) => modifie = true;
		Bouton("Saluer", 16, 66, (s, e) => { liste.Items.Add("Bonjour " + nom.Text); modifie = true; });
		Bouton("Message", 110, 66, (s, e) => MessageBox.Show(this, "Bonjour " + nom.Text, "Salutation", MessageBoxButtons.YesNoCancel, MessageBoxIcon.Question));
		Bouton("Fenêtre", 204, 66, (s, e) => { var f = new Form { Text = "Deuxième fenêtre", ClientSize = new Size(240, 120) }; f.Controls.Add(new Label { Left = 16, Top = 16, Width = 200, Text = "Une autre fenêtre." }); f.Show(); });
		Bouton("Bloquer", 310, 66, (s, e) => Thread.Sleep(Timeout.Infinite));
		Bouton("Tâche", 310, 100, async (s, e) => { for (int i = 1; i <= 10; i++) { await Task.Delay(30); avance.Value = i * 10; } liste.Items.Add("tâche finie"); });
		Controls.Add(liste);
		var combo = new ComboBox { Left = 310, Top = 134, Width = 90 };
		combo.Items.AddRange(new object[] { "un", "deux" }); combo.SelectedIndex = 0;
		Controls.Add(combo);
		Controls.Add(new RadioButton { Left = 310, Top = 160, Width = 90, Text = "Option", Checked = true });
		Controls.Add(new NumericUpDown { Left = 310, Top = 186, Width = 90, Value = 7 });
		Controls.Add(new CheckBox { Left = 16, Top = 192, Width = 200, Text = "Case à cocher", Checked = true });
		Controls.Add(liste);
		Controls.Add(avance);
		Controls.Add(heure);
		var t = new System.Windows.Forms.Timer { Interval = 100 };
		t.Tick += (s, e) => { if (++tics == 5) { heure.Text = "minuterie : 5 tics"; t.Stop(); } };
		t.Start();
		Paint += (s, e) => e.Graphics.FillEllipse(Brushes.SeaGreen, 340, 30, 30, 30);
		FormClosing += (s, e) => {
			if (!modifie) return;
			var r = MessageBox.Show(this, "Enregistrer les modifications ?", "Essai", MessageBoxButtons.YesNoCancel);
			if (r == DialogResult.Cancel) e.Cancel = true;
			if (r == DialogResult.Yes) File.WriteAllText(Environment.GetEnvironmentVariable("TEMP") + "\\essai-gui.txt", nom.Text);
		};
	}
	[STAThread]
	static void Main() {
		Application.EnableVisualStyles();
		Application.Run(new F());
	}
}
