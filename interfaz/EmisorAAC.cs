// Emisor AAC - ventana para manejar el emisor (emisor.exe) sin consola.
// C# 5 / .NET Framework 4 (viene con Windows 10): se compila con el csc.exe de Windows, sin instalar nada.
//
//   EmisorAAC.exe                      abre la ventana
//   EmisorAAC.exe --minimizado         arranca en la bandeja (lo usa "Iniciar con Windows")
//   EmisorAAC.exe --cambiar-modo aac|windows   (interno, como administrador) cambia el controlador del Bluetooth
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Management;
using System.Net;
using System.Runtime.InteropServices;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: System.Reflection.AssemblyTitle("Emisor AAC")]
[assembly: System.Reflection.AssemblyProduct("Emisor AAC")]
[assembly: System.Reflection.AssemblyVersion("1.0.0.0")]

namespace EmisorAAC
{
    static class Programa
    {
        public const string Version = "1.0.0";

        [STAThread]
        static int Main(string[] args)
        {
            if (args.Length == 2 && args[0] == "--cambiar-modo")
                return Controlador.CambiarModo(args[1]);

            bool nuevo;
            using (var unico = new Mutex(true, "EmisorAAC_ventana_unica", out nuevo))
            {
                if (!nuevo)
                {
                    MessageBox.Show("Emisor AAC ya está abierto. Buscalo en la bandeja, junto al reloj.", "Emisor AAC");
                    return 0;
                }
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new Ventana(Array.IndexOf(args, "--minimizado") >= 0));
            }
            return 0;
        }
    }

    // ------------------------------------------------------------------ configuración
    class Configuracion
    {
        public string Ultimo = "";
        public string Usb = "0bda:c821";
        public bool SoloAudio = true;
        public Dictionary<string, string> Nombres = new Dictionary<string, string>();

        public static string Carpeta
        {
            get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "EmisorAAC"); }
        }
        static string Archivo { get { return Path.Combine(Carpeta, "config.txt"); } }

        public static Configuracion Cargar()
        {
            var c = new Configuracion();
            try
            {
                foreach (var l in File.ReadAllLines(Archivo, Encoding.UTF8))
                {
                    int i = l.IndexOf('=');
                    if (i < 0) continue;
                    string k = l.Substring(0, i).Trim(), v = l.Substring(i + 1).Trim();
                    if (k == "ultimo") c.Ultimo = v;
                    else if (k == "usb") c.Usb = v;
                    else if (k == "solo_audio") c.SoloAudio = v != "0";
                    else if (k.StartsWith("nombre ")) c.Nombres[k.Substring(7).ToUpperInvariant()] = v;
                }
            }
            catch { }
            return c;
        }

        public void Guardar()
        {
            try
            {
                Directory.CreateDirectory(Carpeta);
                var sb = new StringBuilder();
                sb.AppendLine("ultimo=" + Ultimo);
                sb.AppendLine("usb=" + Usb);
                sb.AppendLine("solo_audio=" + (SoloAudio ? "1" : "0"));
                foreach (var p in Nombres) sb.AppendLine("nombre " + p.Key + "=" + p.Value);
                File.WriteAllText(Archivo, sb.ToString(), new UTF8Encoding(false));
            }
            catch { }
        }

        public string NombreDe(string dir)
        {
            string n;
            return Nombres.TryGetValue(dir.ToUpperInvariant(), out n) ? n : dir;
        }
    }

    // ------------------------------------------------------------------ controlador del Bluetooth
    // Modo AAC = el adaptador usa WinUSB (lo maneja emisor.exe). Modo Windows = controlador de Realtek.
    static class Controlador
    {
        public static string Vid = "0BDA", Pid = "C821";
        static string HardwareId { get { return "USB\\VID_" + Vid + "&PID_" + Pid; } }

        public enum Modo { Desconocido, Aac, Windows, SinAdaptador }

        public static Modo ModoActual()
        {
            try
            {
                // Win32_PnPEntity.Service dice el controlador que está andando ahora (Win32_PnPSignedDriver
                // puede tardar en actualizarse después de un cambio).
                using (var s = new ManagementObjectSearcher("SELECT Service, Status, DeviceID FROM Win32_PnPEntity WHERE DeviceID LIKE 'USB\\\\VID_" + Vid + "&PID_" + Pid + "%'"))
                {
                    foreach (ManagementObject o in s.Get())
                    {
                        string servicio = (o["Service"] ?? "").ToString().ToLowerInvariant();
                        if (servicio == "winusb") return Modo.Aac;
                        return Modo.Windows;
                    }
                }
                return Modo.SinAdaptador;
            }
            catch { return Modo.Desconocido; }
        }

        // Busca en C:\Windows\INF el paquete de controlador que sirve para este adaptador.
        static string BuscarInf(bool deWinUsb)
        {
            string id = ("VID_" + Vid + "&PID_" + Pid).ToUpperInvariant();
            foreach (var f in Directory.GetFiles(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), "INF"), "oem*.inf"))
            {
                string t;
                try { t = File.ReadAllText(f).ToUpperInvariant(); } catch { continue; }
                if (!t.Contains(id)) continue;
                bool esWinUsb = t.Contains("LIBWDI") || t.Contains("WINUSB.SYS") || t.Contains("NEEDS = WINUSB") || t.Contains("NEEDS=WINUSB");
                if (esWinUsb == deWinUsb) return f;
            }
            return null;
        }

        [DllImport("newdev.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern bool UpdateDriverForPlugAndPlayDevices(IntPtr hwnd, string hardwareId, string infPath, uint flags, out bool reboot);

        // Corre como administrador. 0 = listo, 3 = falta el paquete WinUSB (hay que usar Zadig la primera vez), otro = error.
        public static int CambiarModo(string modo)
        {
            string inf = BuscarInf(modo == "aac");
            if (inf == null) return modo == "aac" ? 3 : 4;
            bool reboot;
            if (!UpdateDriverForPlugAndPlayDevices(IntPtr.Zero, HardwareId, inf, 1 /* INSTALLFLAG_FORCE */, out reboot))
                return 10 + Marshal.GetLastWin32Error() % 1000;
            return 0;
        }
    }

    // ------------------------------------------------------------------ volumen de Windows (Core Audio)
    static class Volumen
    {
        [Guid("5CDF2C82-841E-4546-9722-0CF74078229A"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IAudioEndpointVolume
        {
            int f1(); int f2(); int f3(); int f4();
            int SetMasterVolumeLevelScalar(float nivel, ref Guid contexto);
            int f6();
            int GetMasterVolumeLevelScalar(out float nivel);
            int f8(); int f9(); int f10(); int f11();
            int SetMute([MarshalAs(UnmanagedType.Bool)] bool mudo, ref Guid contexto);
            int GetMute([MarshalAs(UnmanagedType.Bool)] out bool mudo);
        }
        [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IMMDevice { int Activate(ref Guid id, int ctx, IntPtr p, [MarshalAs(UnmanagedType.IUnknown)] out object o); }
        [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IMMDeviceEnumerator { int f1(); int GetDefaultAudioEndpoint(int flujo, int rol, out IMMDevice d); }
        [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class MMDeviceEnumerator { }

        static IAudioEndpointVolume Obtener()
        {
            var e = (IMMDeviceEnumerator)new MMDeviceEnumerator();
            IMMDevice d;
            if (e.GetDefaultAudioEndpoint(0, 0, out d) != 0) return null;
            var g = typeof(IAudioEndpointVolume).GUID;
            object o;
            d.Activate(ref g, 23, IntPtr.Zero, out o);
            return (IAudioEndpointVolume)o;
        }

        public static int Leer()
        {
            try { float n; var v = Obtener(); if (v == null) return -1; v.GetMasterVolumeLevelScalar(out n); return (int)Math.Round(n * 100); }
            catch { return -1; }
        }

        public static void Poner(int porciento)
        {
            try { var v = Obtener(); if (v == null) return; var c = Guid.Empty; v.SetMasterVolumeLevelScalar(porciento / 100f, ref c); }
            catch { }
        }
    }

    // ------------------------------------------------------------------ íconos dibujados (sin emojis)
    static class Iconos
    {
        public static Bitmap Auriculares(int tam, Color color, Color? punto)
        {
            var b = new Bitmap(tam, tam);
            using (var g = Graphics.FromImage(b))
            using (var p = new Pen(color, Math.Max(1.5f, tam / 11f)))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                p.StartCap = p.EndCap = LineCap.Round;
                float m = tam * 0.14f, w = tam - 2 * m;
                g.DrawArc(p, m, m + tam * 0.04f, w, w * 0.95f, 180, 180);
                float cw = tam * 0.2f, ch = tam * 0.34f, y = tam * 0.5f;
                using (var br = new SolidBrush(color))
                {
                    g.FillRectangle(br, m - p.Width / 2, y, cw, ch);
                    g.FillRectangle(br, tam - m - cw + p.Width / 2, y, cw, ch);
                }
                g.DrawLine(p, m, tam * 0.5f, m, y + ch * 0.2f);
                g.DrawLine(p, tam - m, tam * 0.5f, tam - m, y + ch * 0.2f);
                if (punto.HasValue)
                    using (var br = new SolidBrush(punto.Value)) g.FillEllipse(br, tam * 0.36f, tam * 0.62f, tam * 0.28f, tam * 0.28f);
            }
            return b;
        }

        public static Icon Icono(Color color, Color? punto)
        {
            using (var b = Auriculares(32, color, punto)) return Icon.FromHandle(b.GetHicon());
        }

        public static Bitmap Punto(Color c)
        {
            var b = new Bitmap(12, 12);
            using (var g = Graphics.FromImage(b)) { g.SmoothingMode = SmoothingMode.AntiAlias; using (var br = new SolidBrush(c)) g.FillEllipse(br, 1, 1, 10, 10); }
            return b;
        }
    }

    // ------------------------------------------------------------------ ventana
    class Ventana : Form
    {
        static readonly Color Fondo = Color.FromArgb(30, 30, 36), Panel2 = Color.FromArgb(42, 42, 51), Texto = Color.FromArgb(235, 235, 240),
            Tenue = Color.FromArgb(160, 160, 172), Acento = Color.FromArgb(139, 92, 246), Verde = Color.FromArgb(52, 199, 120),
            Ambar = Color.FromArgb(245, 166, 35), Rojo = Color.FromArgb(235, 87, 87);

        Configuracion cfg = Configuracion.Cargar();
        Process emisor;
        bool saliendo, arrancoMinimizado;
        string conectadoA = "", conectandoA = "";
        readonly HashSet<string> vinculados = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        readonly List<string> vinculadosNuevos = new List<string>();

        PictureBox icono;
        Label estado, detalle, aviso, modoTexto;
        Button botonAviso, botonModo;
        TrackBar volumen;
        Label volumenTexto;
        ListView mios, cercanos;
        Button bConectar, bDesconectar, bOlvidar, bBuscar, bVincular;
        CheckBox soloAudio, inicioWindows;
        TextBox registro;
        NotifyIcon bandeja;
        System.Windows.Forms.Timer reloj;
        int volumenVisto = -2;

        public Ventana(bool minimizado)
        {
            arrancoMinimizado = minimizado;
            Text = "Emisor AAC";
            Font = new Font("Segoe UI", 9.5f);
            BackColor = Fondo; ForeColor = Texto;
            ClientSize = new Size(780, 640);
            MinimumSize = new Size(720, 600);
            StartPosition = FormStartPosition.CenterScreen;
            Icon = Iconos.Icono(Color.White, null);
            ArmarControles();
            ArmarBandeja();
            reloj = new System.Windows.Forms.Timer { Interval = 500 };
            reloj.Tick += delegate { RevisarVolumen(); };
            reloj.Start();
            if (minimizado) { ShowInTaskbar = false; WindowState = FormWindowState.Minimized; }
            Shown += delegate { if (arrancoMinimizado) Hide(); Arrancar(); };
        }

        // ---------------------------------------------------------- armado
        Label Etiqueta(string t, float tam, Color c, bool negrita)
        {
            return new Label { Text = t, AutoSize = true, ForeColor = c, Font = new Font("Segoe UI", tam, negrita ? FontStyle.Bold : FontStyle.Regular) };
        }

        Button Boton(string t, bool principal)
        {
            var b = new Button { Text = t, AutoSize = true, FlatStyle = FlatStyle.Flat, BackColor = principal ? Acento : Panel2, ForeColor = Texto, Padding = new Padding(8, 2, 8, 2), Cursor = Cursors.Hand };
            b.FlatAppearance.BorderColor = principal ? Acento : Color.FromArgb(70, 70, 82);
            // los botones planos no se ven desactivados: atenuarlos a mano
            b.EnabledChanged += delegate
            {
                b.BackColor = b.Enabled ? (principal ? Acento : Panel2) : Color.FromArgb(48, 48, 56);
                b.FlatAppearance.BorderColor = b.Enabled ? (principal ? Acento : Color.FromArgb(70, 70, 82)) : Color.FromArgb(60, 60, 70);
            };
            return b;
        }

        ListView Lista(params string[] columnas)
        {
            var l = new ListView { View = View.Details, FullRowSelect = true, MultiSelect = false, HideSelection = false, BackColor = Panel2, ForeColor = Texto, BorderStyle = BorderStyle.None, Dock = DockStyle.Fill, HeaderStyle = ColumnHeaderStyle.Nonclickable };
            l.SmallImageList = new ImageList { ImageSize = new Size(20, 20), ColorDepth = ColorDepth.Depth32Bit };
            l.SmallImageList.Images.Add("aur", Iconos.Auriculares(20, Tenue, null));
            l.SmallImageList.Images.Add("aur_on", Iconos.Auriculares(20, Verde, null));
            foreach (var c in columnas) l.Columns.Add(c);
            // encabezados oscuros, a tono con la ventana
            l.OwnerDraw = true;
            l.DrawColumnHeader += delegate (object s, DrawListViewColumnHeaderEventArgs e)
            {
                using (var f = new SolidBrush(Color.FromArgb(55, 55, 66))) e.Graphics.FillRectangle(f, e.Bounds);
                TextRenderer.DrawText(e.Graphics, e.Header.Text, l.Font, new Rectangle(e.Bounds.X + 6, e.Bounds.Y, e.Bounds.Width - 6, e.Bounds.Height), Tenue, TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            };
            l.DrawItem += delegate (object s, DrawListViewItemEventArgs e) { e.DrawDefault = true; };
            l.DrawSubItem += delegate (object s, DrawListViewSubItemEventArgs e) { e.DrawDefault = true; };
            l.MinimumSize = new Size(0, 90);
            l.Resize += delegate { AjustarColumnas(l); };
            return l;
        }

        static void AjustarColumnas(ListView l)
        {
            int total = l.ClientSize.Width, n = l.Columns.Count;
            if (n == 0 || total <= 0) return;
            l.Columns[0].Width = (int)(total * (n == 2 ? 0.55 : 0.46));
            for (int i = 1; i < n; i++) l.Columns[i].Width = (total - l.Columns[0].Width) / (n - 1) - 2;
        }

        void ArmarControles()
        {
            // Acomodo con Dock: arriba estado, aviso, volumen y "Mis auriculares"; abajo opciones y registro;
            // "Conectar otros auriculares" ocupa lo que sobra.
            var raiz = new Panel { Dock = DockStyle.Fill, Padding = new Padding(16), BackColor = Fondo };
            Controls.Add(raiz);
            var arriba = new List<Control>();
            var abajo = new List<Control>();
            Control relleno = null;

            // estado
            var cab = new TableLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, ColumnCount = 2, BackColor = Panel2, Padding = new Padding(12), Margin = new Padding(0, 0, 0, 10) };
            cab.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 70));
            cab.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            icono = new PictureBox { Size = new Size(56, 56), Image = Iconos.Auriculares(56, Tenue, null), Margin = new Padding(0, 0, 10, 0) };
            var textos = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, AutoSize = true, WrapContents = false };
            estado = Etiqueta("Arrancando...", 15, Texto, true);
            detalle = Etiqueta("", 10, Tenue, false);
            textos.Controls.Add(estado); textos.Controls.Add(detalle);
            cab.Controls.Add(icono, 0, 0); cab.Controls.Add(textos, 1, 0);
            arriba.Add(cab);

            // aviso (falta VB-CABLE, modo Windows, etc.)
            var fila = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, BackColor = Color.FromArgb(60, 48, 20), Padding = new Padding(10, 6, 10, 6), Margin = new Padding(0, 0, 0, 10), Visible = false, WrapContents = true };
            aviso = Etiqueta("", 9.5f, Color.FromArgb(255, 220, 160), false);
            aviso.MaximumSize = new Size(520, 0);
            botonAviso = Boton("", true);
            fila.Controls.Add(aviso); fila.Controls.Add(botonAviso);
            arriba.Add(fila);

            // volumen
            var vol = new TableLayoutPanel { AutoSize = true, ColumnCount = 3, Padding = new Padding(0, 10, 0, 2) };
            vol.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            vol.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            vol.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 64));
            vol.Controls.Add(Etiqueta("Volumen", 10, Texto, true), 0, 0);
            volumen = new TrackBar { Minimum = 0, Maximum = 100, TickStyle = TickStyle.None, Dock = DockStyle.Fill, BackColor = Fondo };
            volumen.Scroll += delegate { Volumen.Poner(volumen.Value); volumenTexto.Text = volumen.Value + " %"; volumenVisto = volumen.Value; };
            volumenTexto = Etiqueta("", 10, Tenue, false);
            vol.Controls.Add(volumen, 1, 0); vol.Controls.Add(volumenTexto, 2, 0);
            arriba.Add(vol);

            // mis auriculares
            mios = Lista("Nombre", "Estado");
            mios.SelectedIndexChanged += delegate { ActualizarBotones(); };
            mios.DoubleClick += delegate { Conectar(Seleccion(mios)); };
            bConectar = Boton("Conectar", true); bConectar.Click += delegate { Conectar(Seleccion(mios)); };
            bDesconectar = Boton("Desconectar", false); bDesconectar.Click += delegate { Enviar("desconectar"); };
            bOlvidar = Boton("Olvidar", false); bOlvidar.Click += delegate { Olvidar(Seleccion(mios)); };
            var secMios = Seccion("Mis auriculares", "Los que ya están vinculados con el emisor.", mios, bConectar, bDesconectar, bOlvidar);
            secMios.Height = 185;
            arriba.Add(secMios);

            // cercanos
            cercanos = Lista("Nombre", "Tipo", "Señal");
            cercanos.SelectedIndexChanged += delegate { ActualizarBotones(); };
            cercanos.DoubleClick += delegate { Vincular(); };
            bBuscar = Boton("Buscar", false); bBuscar.Click += delegate { Buscar(); };
            bVincular = Boton("Vincular y conectar", true); bVincular.Click += delegate { Vincular(); };
            soloAudio = new CheckBox { Text = "Solo auriculares y parlantes", Checked = cfg.SoloAudio, AutoSize = true, ForeColor = Tenue, Margin = new Padding(12, 6, 0, 0) };
            soloAudio.CheckedChanged += delegate { cfg.SoloAudio = soloAudio.Checked; cfg.Guardar(); FiltrarCercanos(); };
            relleno = (Seccion("Conectar otros auriculares", "Poné los auriculares en modo de vinculación (casi siempre: mantener apretado el botón hasta que titile la luz) y tocá Buscar.", cercanos, bBuscar, bVincular, soloAudio));

            // modo y opciones
            var pie = new FlowLayoutPanel { AutoSize = true, Padding = new Padding(0, 8, 0, 0), WrapContents = true };
            modoTexto = Etiqueta("Modo: ...", 9.5f, Tenue, false);
            modoTexto.Margin = new Padding(0, 8, 8, 0);
            botonModo = Boton("Usar el Bluetooth de Windows", false);
            botonModo.Click += delegate { CambiarModo(); };
            inicioWindows = new CheckBox { Text = "Iniciar con Windows", AutoSize = true, ForeColor = Tenue, Checked = InicioConWindows(), Margin = new Padding(16, 8, 0, 0) };
            inicioWindows.CheckedChanged += delegate { PonerInicioConWindows(inicioWindows.Checked); };
            var verRegistro = new CheckBox { Text = "Ver detalles", AutoSize = true, ForeColor = Tenue, Margin = new Padding(16, 8, 0, 0) };
            verRegistro.CheckedChanged += delegate
            {
                registro.Visible = verRegistro.Checked;
                if (verRegistro.Checked && WindowState == FormWindowState.Normal) Height += 140; else if (WindowState == FormWindowState.Normal) Height -= 140;
            };
            pie.Controls.Add(modoTexto); pie.Controls.Add(botonModo); pie.Controls.Add(inicioWindows); pie.Controls.Add(verRegistro);
            abajo.Add(pie);

            registro = new TextBox { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, Height = 130, Dock = DockStyle.Fill, BackColor = Color.FromArgb(20, 20, 24), ForeColor = Tenue, BorderStyle = BorderStyle.None, Font = new Font("Consolas", 8.5f), Visible = false };
            abajo.Add(registro);
            // en WinForms se acomoda primero el último agregado: relleno, luego los de arriba al revés, luego los de abajo
            relleno.Dock = DockStyle.Fill;
            raiz.Controls.Add(relleno);
            for (int i = arriba.Count - 1; i >= 0; i--) { arriba[i].Dock = DockStyle.Top; raiz.Controls.Add(arriba[i]); }
            for (int i = 0; i < abajo.Count; i++) { abajo[i].Dock = DockStyle.Bottom; raiz.Controls.Add(abajo[i]); }
            ActualizarBotones();
        }

        Control Seccion(string titulo, string ayuda, ListView lista, params Control[] botones)
        {
            var t = new TableLayoutPanel { ColumnCount = 1, Padding = new Padding(0, 6, 0, 6) };
            t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            t.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            t.Controls.Add(Etiqueta(titulo, 11, Texto, true));
            var a = Etiqueta(ayuda, 9, Tenue, false); a.MaximumSize = new Size(700, 0);
            t.Controls.Add(a);
            t.Controls.Add(lista);
            var f = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, Margin = new Padding(0, 6, 0, 0) };
            foreach (var b in botones) f.Controls.Add(b);
            t.Controls.Add(f);
            return t;
        }

        void ArmarBandeja()
        {
            var menu = new ContextMenuStrip();
            menu.Items.Add("Abrir Emisor AAC", null, delegate { Mostrar(); });
            menu.Items.Add("Desconectar auriculares", null, delegate { Enviar("desconectar"); });
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add("Salir (el sonido vuelve a la notebook)", null, delegate { Salir(); });
            bandeja = new NotifyIcon { Icon = Iconos.Icono(Color.White, null), Text = "Emisor AAC", Visible = true, ContextMenuStrip = menu };
            bandeja.DoubleClick += delegate { Mostrar(); };
            bandeja.MouseClick += delegate (object s, MouseEventArgs e) { if (e.Button == MouseButtons.Left) Mostrar(); };
        }

        void Mostrar()
        {
            ShowInTaskbar = true; Show(); WindowState = FormWindowState.Normal; Activate();
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (!saliendo && e.CloseReason == CloseReason.UserClosing)
            {
                // cerrar la ventana no corta la música: queda en la bandeja
                e.Cancel = true;
                Hide();
                bandeja.ShowBalloonTip(3000, "Emisor AAC sigue andando", "Para apagarlo: clic derecho en el ícono de los auriculares, junto al reloj, y Salir.", ToolTipIcon.Info);
                return;
            }
            ApagarEmisor();
            bandeja.Visible = false;
            base.OnFormClosing(e);
        }

        void Salir() { saliendo = true; Close(); }

        // ---------------------------------------------------------- emisor.exe
        string RutaEmisor { get { return Path.Combine(Application.StartupPath, "emisor.exe"); } }

        void Arrancar()
        {
            string[] usb = cfg.Usb.Split(':');
            if (usb.Length == 2) { Controlador.Vid = usb[0].ToUpperInvariant(); Controlador.Pid = usb[1].ToUpperInvariant(); }
            if (!HayCable())
            {
                MostrarAviso("Falta VB-CABLE, la salida de sonido virtual. Sin ella la notebook también suena y el volumen no funciona.", "Instalar VB-CABLE", delegate { InstalarCable(); });
            }
            var modo = Controlador.ModoActual();
            MostrarModo(modo);
            if (modo == Controlador.Modo.Windows) return;
            if (modo == Controlador.Modo.SinAdaptador)
            {
                PonerEstado("No encuentro el adaptador Bluetooth", "Adaptador USB " + cfg.Usb + " no conectado.", Rojo);
                return;
            }
            ArrancarEmisor();
        }

        void ArrancarEmisor()
        {
            if (emisor != null && !emisor.HasExited) return;
            if (!File.Exists(RutaEmisor)) { PonerEstado("Falta emisor.exe", RutaEmisor, Rojo); return; }
            Directory.CreateDirectory(Configuracion.Carpeta);
            string usb = cfg.Usb.Split(':').Length == 2 ? " --vid " + cfg.Usb.Split(':')[0] + " --pid " + cfg.Usb.Split(':')[1] : "";
            var psi = new ProcessStartInfo(RutaEmisor, "--control --datos \"" + Configuracion.Carpeta + "\"" + usb + (cfg.Ultimo != "" ? " " + cfg.Ultimo : ""))
            {
                UseShellExecute = false, CreateNoWindow = true, RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8, WorkingDirectory = Configuracion.Carpeta
            };
            emisor = new Process { StartInfo = psi, EnableRaisingEvents = true };
            emisor.OutputDataReceived += delegate (object s, DataReceivedEventArgs e) { if (e.Data != null) EnUi(delegate { Linea(e.Data); }); };
            emisor.ErrorDataReceived += delegate (object s, DataReceivedEventArgs e) { if (e.Data != null) EnUi(delegate { Anotar(e.Data); }); };
            var p = emisor;
            emisor.Exited += delegate { EnUi(delegate { EmisorTermino(p); }); };
            emisor.Start();
            emisor.BeginOutputReadLine();
            emisor.BeginErrorReadLine();
            PonerEstado("Encendiendo el Bluetooth...", "", Ambar);
        }

        void EmisorTermino(Process p)
        {
            if (p != emisor) return;
            conectadoA = conectandoA = "";
            if (saliendo) return;
            int codigo = -1;
            try { codigo = p.ExitCode; } catch { }
            if (codigo == 2) return;   // sin adaptador: ya se mostró
            PonerEstado("El emisor se detuvo", "Tocá Conectar para volver a arrancarlo.", Rojo);
            ActualizarListaMios();
        }

        void ApagarEmisor()
        {
            var p = emisor;
            emisor = null;
            if (p == null) return;
            try
            {
                if (!p.HasExited)
                {
                    p.StandardInput.WriteLine("salir");
                    p.StandardInput.Flush();
                    if (!p.WaitForExit(5000)) p.Kill();
                }
            }
            catch { }
            // por las dudas: el sonido de Windows vuelve a la notebook
            try { var r = Process.Start(new ProcessStartInfo(RutaEmisor, "--restaurar-salida --datos \"" + Configuracion.Carpeta + "\"") { UseShellExecute = false, CreateNoWindow = true }); r.WaitForExit(5000); } catch { }
        }

        void Enviar(string orden)
        {
            if (emisor == null || emisor.HasExited)
            {
                if (orden == "desconectar") return;
                ArrancarEmisor();
            }
            try { emisor.StandardInput.WriteLine(orden); emisor.StandardInput.Flush(); } catch { }
        }

        void EnUi(MethodInvoker m)
        {
            if (IsDisposed) return;
            try { BeginInvoke(m); } catch { }
        }

        void Anotar(string l)
        {
            if (registro.TextLength > 60000) registro.Text = registro.Text.Substring(30000);
            registro.AppendText(l + Environment.NewLine);
        }

        // ---------------------------------------------------------- mensajes del emisor
        void Linea(string l)
        {
            if (!l.StartsWith("@")) { Anotar(l); return; }
            string[] p = l.Substring(1).Split(new[] { ' ' }, 2);
            string tipo = p[0], resto = p.Length > 1 ? p[1] : "";
            string[] a = resto.Split(new[] { ' ' }, 4);
            switch (tipo)
            {
                case "listo":
                    PonerEstado("Listo", "Elegí unos auriculares y tocá Conectar.", Tenue);
                    break;
                case "sin_adaptador":
                    MostrarModo(Controlador.ModoActual());
                    PonerEstado("El Bluetooth está en modo Windows", "Para usar AAC tocá \"Activar modo AAC\" abajo.", Ambar);
                    break;
                case "vinculado":
                    vinculadosNuevos.Add(resto.Trim());
                    break;
                case "fin_vinculados":
                    vinculados.Clear();
                    foreach (var v in vinculadosNuevos) vinculados.Add(v);
                    vinculadosNuevos.Clear();
                    ActualizarListaMios();
                    break;
                case "encontrado":
                    AgregarCercano(a[0], a.Length > 1 ? a[1] : "0", a.Length > 2 ? a[2] : "0", a.Length > 3 ? a[3] : null);
                    break;
                case "nombre":
                    {
                        string[] n = resto.Split(new[] { ' ' }, 2);
                        if (n.Length == 2) PonerNombreCercano(n[0], n[1]);
                        break;
                    }
                case "busqueda_fin":
                    bBuscar.Enabled = true; bBuscar.Text = "Buscar";
                    if (cercanos.Items.Count == 0) Anotar("No apareció ningún dispositivo. ¿Están en modo de vinculación?");
                    break;
                case "conectando":
                    conectandoA = a[0];
                    PonerEstado("Conectando con " + cfg.NombreDe(a[0]) + "...", "Si es la primera vez, los auriculares tienen que estar en modo de vinculación.", Ambar);
                    ActualizarListaMios();
                    break;
                case "no_conecta":
                    PonerEstado("No conecta con " + cfg.NombreDe(a[0]), "¿Están prendidos y fuera del estuche? Sigo intentando cada 5 segundos.", Ambar);
                    break;
                case "conectado":
                    conectadoA = a[0]; conectandoA = "";
                    vinculados.Add(a[0]);
                    GuardarNombreSiLoSe(a[0]);
                    PonerEstado("Conectado a " + cfg.NombreDe(a[0]), "Acordando el códec...", Ambar);
                    ActualizarListaMios();
                    break;
                case "codec":
                    if (a.Length >= 4)
                        detalleCodec = a[0] == "AAC"
                            ? "AAC  " + (int.Parse(a[1]) / 1000.0).ToString("0.#") + " kHz  " + (a[2] == "2" ? "estéreo" : "mono") + "  " + (int.Parse(a[3]) / 1000) + " kbit/s"
                            : "SBC  " + (int.Parse(a[1]) / 1000.0).ToString("0.#") + " kHz  " + (a[2] == "2" ? "estéreo" : "mono") + "  bitpool " + a[3] + "  (no tienen AAC)";
                    break;
                case "sonando":
                    cfg.Ultimo = conectadoA; cfg.Guardar();
                    PonerEstado("Sonando en " + cfg.NombreDe(conectadoA), detalleCodec, Verde);
                    break;
                case "pausado":
                    PonerEstado("En pausa: " + cfg.NombreDe(conectadoA), detalleCodec, Ambar);
                    break;
                case "desconectado":
                    conectadoA = "";
                    PonerEstado("Desconectado", "El sonido vuelve a la notebook.", Tenue);
                    ActualizarListaMios();
                    break;
                case "aviso":
                    Anotar(resto);
                    MessageBox.Show(this, resto, "Emisor AAC");
                    break;
            }
            ActualizarBotones();
        }
        string detalleCodec = "";

        void PonerEstado(string titulo, string sub, Color color)
        {
            estado.Text = titulo;
            detalle.Text = sub;
            var vieja = icono.Image;
            icono.Image = Iconos.Auriculares(56, color == Tenue ? Tenue : Texto, color == Tenue ? (Color?)null : color);
            if (vieja != null) vieja.Dispose();
            bandeja.Text = (titulo.Length > 60 ? titulo.Substring(0, 60) : titulo);
            bandeja.Icon = Iconos.Icono(Color.White, color == Tenue ? (Color?)null : color);
        }

        void MostrarAviso(string texto, string boton, EventHandler accion)
        {
            aviso.Text = texto;
            botonAviso.Text = boton;
            botonAviso.Visible = boton != null;
            foreach (EventHandler h in avisoAcciones) botonAviso.Click -= h;
            avisoAcciones.Clear();
            if (accion != null) { botonAviso.Click += accion; avisoAcciones.Add(accion); }
            aviso.Parent.Visible = true;
        }
        readonly List<EventHandler> avisoAcciones = new List<EventHandler>();
        void OcultarAviso() { aviso.Parent.Visible = false; }

        // ---------------------------------------------------------- listas
        static string Seleccion(ListView l) { return l.SelectedItems.Count > 0 ? (string)l.SelectedItems[0].Tag : null; }

        void ActualizarListaMios()
        {
            string sel = Seleccion(mios);
            mios.BeginUpdate();
            mios.Items.Clear();
            foreach (var d in vinculados)
            {
                string est = d.Equals(conectadoA, StringComparison.OrdinalIgnoreCase) ? "Conectado" :
                             d.Equals(conectandoA, StringComparison.OrdinalIgnoreCase) ? "Conectando..." :
                             d.Equals(cfg.Ultimo, StringComparison.OrdinalIgnoreCase) ? "Último usado" : "";
                var it = new ListViewItem(new[] { cfg.NombreDe(d) + (cfg.NombreDe(d) == d ? "" : "   " + d), est }) { Tag = d, ImageKey = est == "Conectado" ? "aur_on" : "aur" };
                mios.Items.Add(it);
                if (d == sel) it.Selected = true;
            }
            mios.EndUpdate();
            AjustarColumnas(mios);
        }

        class Cercano { public string Dir, Nombre; public uint Clase; public int Rssi; }
        readonly Dictionary<string, Cercano> encontrados = new Dictionary<string, Cercano>(StringComparer.OrdinalIgnoreCase);

        static bool EsAudio(uint clase) { return ((clase >> 8) & 0x1F) == 0x04; }

        static string Tipo(uint clase)
        {
            uint mayor = (clase >> 8) & 0x1F, menor = (clase >> 2) & 0x3F;
            switch (mayor)
            {
                case 1: return "Computadora";
                case 2: return "Teléfono";
                case 4: return menor == 1 || menor == 2 ? "Auriculares con micrófono" : menor == 6 ? "Auriculares" : menor == 5 ? "Parlante" : "Audio";
                case 5: return "Teclado o mouse";
                default: return "Otro";
            }
        }

        static string Senal(int rssi)
        {
            if (rssi == 0) return "";
            return rssi > -60 ? "Muy buena" : rssi > -75 ? "Buena" : "Débil";
        }

        void AgregarCercano(string dir, string claseHex, string rssi, string nombre)
        {
            var c = new Cercano { Dir = dir, Nombre = nombre, Clase = Convert.ToUInt32(claseHex, 16) };
            int.TryParse(rssi, out c.Rssi);
            encontrados[dir] = c;
            if (nombre != null) cfg.Nombres[dir.ToUpperInvariant()] = nombre;
            FiltrarCercanos();
        }

        void PonerNombreCercano(string dir, string nombre)
        {
            Cercano c;
            if (encontrados.TryGetValue(dir, out c)) c.Nombre = nombre;
            cfg.Nombres[dir.ToUpperInvariant()] = nombre;
            if (vinculados.Contains(dir)) { cfg.Guardar(); ActualizarListaMios(); }
            FiltrarCercanos();
        }

        void FiltrarCercanos()
        {
            string sel = Seleccion(cercanos);
            cercanos.BeginUpdate();
            cercanos.Items.Clear();
            foreach (var c in encontrados.Values)
            {
                if (soloAudio.Checked && !EsAudio(c.Clase)) continue;
                var it = new ListViewItem(new[] { (c.Nombre ?? "(sin nombre)") + "   " + c.Dir, Tipo(c.Clase), Senal(c.Rssi) }) { Tag = c.Dir, ImageKey = "aur" };
                cercanos.Items.Add(it);
                if (c.Dir == sel) it.Selected = true;
            }
            cercanos.EndUpdate();
            AjustarColumnas(cercanos);
        }

        void GuardarNombreSiLoSe(string dir)
        {
            Cercano c;
            if (encontrados.TryGetValue(dir, out c) && c.Nombre != null) cfg.Nombres[dir.ToUpperInvariant()] = c.Nombre;
            cfg.Guardar();
        }

        void ActualizarBotones()
        {
            string m = Seleccion(mios);
            bConectar.Enabled = m != null && !m.Equals(conectadoA, StringComparison.OrdinalIgnoreCase);
            bOlvidar.Enabled = m != null;
            bDesconectar.Enabled = conectadoA != "" || conectandoA != "";
            bVincular.Enabled = Seleccion(cercanos) != null;
        }

        // ---------------------------------------------------------- acciones
        void Conectar(string dir)
        {
            if (dir == null) return;
            Enviar("conectar " + dir);
        }

        void Olvidar(string dir)
        {
            if (dir == null) return;
            if (MessageBox.Show(this, "¿Olvidar " + cfg.NombreDe(dir) + "?\nPara volver a usarlos vas a tener que vincularlos de nuevo.", "Emisor AAC", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            Enviar("olvidar " + dir);
            if (cfg.Ultimo.Equals(dir, StringComparison.OrdinalIgnoreCase)) { cfg.Ultimo = ""; cfg.Guardar(); }
        }

        void Buscar()
        {
            encontrados.Clear();
            FiltrarCercanos();
            bBuscar.Enabled = false; bBuscar.Text = "Buscando...";
            Enviar("buscar");
        }

        void Vincular()
        {
            string dir = Seleccion(cercanos);
            if (dir == null) return;
            GuardarNombreSiLoSe(dir);
            Enviar("conectar " + dir);
        }

        void RevisarVolumen()
        {
            if (!Visible) return;
            int v = Volumen.Leer();
            if (v < 0 || v == volumenVisto) return;
            volumenVisto = v;
            volumen.Value = Math.Max(0, Math.Min(100, v));
            volumenTexto.Text = v + " %";
        }

        // ---------------------------------------------------------- modo del adaptador
        void MostrarModo(Controlador.Modo m)
        {
            switch (m)
            {
                case Controlador.Modo.Aac:
                    modoTexto.Text = "Modo: AAC (el Bluetooth lo maneja este programa)";
                    botonModo.Text = "Usar el Bluetooth de Windows";
                    break;
                case Controlador.Modo.Windows:
                    modoTexto.Text = "Modo: Bluetooth de Windows (solo SBC)";
                    botonModo.Text = "Activar modo AAC";
                    PonerEstado("El Bluetooth lo está usando Windows", "Tocá \"Activar modo AAC\" para usar este programa.", Ambar);
                    break;
                case Controlador.Modo.SinAdaptador:
                    modoTexto.Text = "Modo: no hay adaptador " + cfg.Usb;
                    botonModo.Text = "Volver a revisar";
                    break;
                default:
                    modoTexto.Text = "Modo: no lo pude averiguar";
                    botonModo.Text = "Volver a revisar";
                    break;
            }
        }

        void CambiarModo()
        {
            var actual = Controlador.ModoActual();
            if (actual != Controlador.Modo.Aac && actual != Controlador.Modo.Windows) { MostrarModo(actual); if (actual != Controlador.Modo.SinAdaptador) ArrancarEmisor(); return; }
            string destino = actual == Controlador.Modo.Aac ? "windows" : "aac";
            if (destino == "windows")
            {
                if (MessageBox.Show(this, "El Bluetooth vuelve a Windows: los auriculares se conectan desde Configuración, con SBC.\nEste programa deja de mandar sonido hasta que actives el modo AAC otra vez.\n\n¿Seguir?", "Emisor AAC", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
                ApagarEmisor();
            }
            PonerEstado("Cambiando el controlador del Bluetooth...", "Windows va a pedir permiso de administrador.", Ambar);
            Application.DoEvents();
            int r;
            try
            {
                var p = Process.Start(new ProcessStartInfo(Application.ExecutablePath, "--cambiar-modo " + destino) { Verb = "runas", UseShellExecute = true });
                p.WaitForExit();
                r = p.ExitCode;
            }
            catch { r = -1; }
            if (r == 3)
            {
                AbrirZadig();
                return;
            }
            if (r != 0)
            {
                MostrarModo(Controlador.ModoActual());
                PonerEstado("No se pudo cambiar el controlador", r == -1 ? "No se dio el permiso de administrador." : "Código " + r + ".", Rojo);
                return;
            }
            Thread.Sleep(2500);
            var nuevo = Controlador.ModoActual();
            MostrarModo(nuevo);
            if (nuevo == Controlador.Modo.Aac) ArrancarEmisor();
            else if (nuevo == Controlador.Modo.Windows)
            {
                if (MessageBox.Show(this, "Listo: el Bluetooth es de Windows otra vez.\n¿Abrir la configuración de Bluetooth para conectar los auriculares?", "Emisor AAC", MessageBoxButtons.YesNo) == DialogResult.Yes)
                    Process.Start("ms-settings:bluetooth");
            }
        }

        void AbrirZadig()
        {
            string zadig = Path.Combine(Application.StartupPath, "herramientas", "zadig.exe");
            MessageBox.Show(this,
                "Es la primera vez en esta PC: hay que poner el controlador WinUSB con Zadig.\n\n" +
                "1. Windows pide permiso: tocá Sí.\n" +
                "2. En la lista de arriba elegí el adaptador Bluetooth (USB ID " + cfg.Usb.Replace(":", " ").ToUpperInvariant() + ").\n" +
                "   Si no aparece: menú Options > List All Devices.\n" +
                "3. A la derecha de la flecha verde tiene que decir WinUSB.\n" +
                "4. Tocá Replace Driver y esperá a que termine.\n\n" +
                "Después de eso este botón cambia de modo solo, sin Zadig.", "Emisor AAC - primera vez");
            try
            {
                var p = Process.Start(new ProcessStartInfo(zadig) { Verb = "runas", UseShellExecute = true, WorkingDirectory = Path.GetDirectoryName(zadig) });
                p.WaitForExit();
            }
            catch { }
            var m = Controlador.ModoActual();
            MostrarModo(m);
            if (m == Controlador.Modo.Aac) ArrancarEmisor();
        }

        // ---------------------------------------------------------- VB-CABLE
        static bool HayCable()
        {
            try
            {
                using (var s = new ManagementObjectSearcher("SELECT Name FROM Win32_PnPEntity WHERE Name LIKE 'CABLE Input%'"))
                    return s.Get().Count > 0;
            }
            catch { return true; }
        }

        void InstalarCable()
        {
            const string url = "https://download.vb-audio.com/Download_CABLE/VBCABLE_Driver_Pack46.zip";
            if (MessageBox.Show(this, "Voy a bajar VB-CABLE de su página oficial (vb-audio.com) e instalarlo.\nEs gratis (donationware) y es de VB-Audio Software, no de este programa.\n\nCuando se abra: tocá Sí, después \"Install Driver\" y al final OK.\n\n¿Seguir?", "Instalar VB-CABLE", MessageBoxButtons.YesNo) != DialogResult.Yes) return;
            string carpeta = Path.Combine(Path.GetTempPath(), "EmisorAAC-vbcable-" + DateTime.Now.Ticks);
            try
            {
                Directory.CreateDirectory(carpeta);
                string zip = Path.Combine(carpeta, "vbcable.zip");
                ServicePointManager.SecurityProtocol = (SecurityProtocolType)3072;   // TLS 1.2
                PonerEstado("Bajando VB-CABLE...", url, Ambar);
                Application.DoEvents();
                using (var w = new WebClient()) w.DownloadFile(url, zip);
                System.IO.Compression.ZipFile.ExtractToDirectory(zip, carpeta);
                string setup = Path.Combine(carpeta, Environment.Is64BitOperatingSystem ? "VBCABLE_Setup_x64.exe" : "VBCABLE_Setup.exe");
                for (int i = 0; i < 20 && !File.Exists(setup); i++) Thread.Sleep(500);
                var firma = new X509Certificate2(X509Certificate.CreateFromSignedFile(setup));
                if (!firma.Subject.Contains("BUREL VINCENT")) throw new Exception("La firma del instalador no es de VB-Audio: " + firma.Subject);
                var p = Process.Start(new ProcessStartInfo(setup) { Verb = "runas", UseShellExecute = true, WorkingDirectory = carpeta });
                p.WaitForExit();
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, "No se pudo instalar VB-CABLE: " + ex.Message + "\nPodés bajarlo a mano de https://vb-audio.com/Cable/", "Emisor AAC");
            }
            if (HayCable())
            {
                OcultarAviso();
                MessageBox.Show(this, "VB-CABLE quedó instalado. VB-Audio recomienda reiniciar la PC una vez.", "Emisor AAC");
            }
            PonerEstado("Listo", "", Tenue);
        }

        // ---------------------------------------------------------- iniciar con Windows
        const string ClaveInicio = @"Software\Microsoft\Windows\CurrentVersion\Run";

        static bool InicioConWindows()
        {
            using (var k = Registry.CurrentUser.OpenSubKey(ClaveInicio)) return k != null && k.GetValue("EmisorAAC") != null;
        }

        static void PonerInicioConWindows(bool si)
        {
            using (var k = Registry.CurrentUser.CreateSubKey(ClaveInicio))
            {
                if (si) k.SetValue("EmisorAAC", "\"" + Application.ExecutablePath + "\" --minimizado");
                else k.DeleteValue("EmisorAAC", false);
            }
        }
    }
}
