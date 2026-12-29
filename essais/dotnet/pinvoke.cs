using System;
using System.Runtime.InteropServices;
class P {
	[DllImport("kernel32.dll")] static extern uint GetTickCount();
	static void Main() { Console.WriteLine("avant"); Console.WriteLine(GetTickCount() > 0); }
}
