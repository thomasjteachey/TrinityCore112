# Records what one program plays, and nothing else on the PC, into a WAV (float, stereo, 48 kHz):
#   pwsh -NoProfile -File record_client_sound.ps1 -Profile <client folder> -Out <file.wav> [-WaitSeconds 120] [-MaxSeconds 900]
#   pwsh -NoProfile -File record_client_sound.ps1 -Id <process id> -Out <file.wav>
# It waits for the client of that profile, records until it closes and writes <file.wav>.start: the PC's clock (unix seconds) at the
# first sample. Windows' process loopback (Windows 10 2004 and later); no driver, no window, nothing to install.
param([string]$Profile, [int]$Id, [Parameter(Mandatory)][string]$Out, [int]$WaitSeconds = 120, [int]$MaxSeconds = 900)
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System; using System.IO; using System.Runtime.InteropServices; using System.Threading; using System.Diagnostics;
public static class ClientSound {
    [StructLayout(LayoutKind.Sequential)] struct Params { public int Type; public uint Pid; public int Mode; }
    [StructLayout(LayoutKind.Sequential)] struct PropVariant { public ushort vt; ushort r1, r2, r3; public int cb; public IntPtr data; }
    [StructLayout(LayoutKind.Sequential, Pack = 2)] struct Wave { public ushort tag, ch; public uint rate, bytes; public ushort align, bits, cb; }
    [ComImport, Guid("41D949AB-9862-444A-80F6-C261334DA5EB"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IHandler { void ActivateCompleted(IOperation op); }
    [ComImport, Guid("72A22D78-CDE4-431D-B8CC-843A71199B6D"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IOperation { void GetActivateResult(out int hr, [MarshalAs(UnmanagedType.IUnknown)] out object it); }
    [ComImport, Guid("94EA2B94-E9CC-49E0-C0FF-EE64CA8F5B90"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IAgile { }
    [ComImport, Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IAudioClient {
        void Initialize(int share, uint flags, long buffer, long period, ref Wave format, IntPtr session);
        void GetBufferSize(out uint n); void GetStreamLatency(out long l); void GetCurrentPadding(out uint n);
        void IsFormatSupported(int share, IntPtr f, out IntPtr c); void GetMixFormat(out IntPtr f); void GetDevicePeriod(out long d, out long m);
        void Start(); void Stop(); void Reset(); void SetEventHandle(IntPtr h);
        void GetService(ref Guid iid, [MarshalAs(UnmanagedType.IUnknown)] out object it);
    }
    [ComImport, Guid("C8ADBD64-E71E-48a0-A4DE-185C395CD317"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface ICapture {
        [PreserveSig] int GetBuffer(out IntPtr data, out uint frames, out uint flags, out ulong pos, out ulong qpc);
        void ReleaseBuffer(uint frames); void GetNextPacketSize(out uint frames);
    }
    class Handler : IHandler, IAgile {
        public ManualResetEvent done = new ManualResetEvent(false); public int hr; public object it;
        public void ActivateCompleted(IOperation op) { op.GetActivateResult(out hr, out it); done.Set(); }
    }
    [DllImport("Mmdevapi.dll", ExactSpelling = true, PreserveSig = false)]
    static extern void ActivateAudioInterfaceAsync([MarshalAs(UnmanagedType.LPWStr)] string path, ref Guid iid, ref PropVariant p, IHandler h, out IOperation op);
    [DllImport("kernel32.dll")] static extern void GetSystemTimePreciseAsFileTime(out long t);
    const int Rate = 48000;
    // On a thread of its own: Windows hands the audio objects to the multithreaded apartment, and PowerShell's own thread is not in it.
    public static string Record(int pid, string path, int maxSeconds) {
        string said = null;
        var t = new Thread(() => { try { said = Run(pid, path, maxSeconds); } catch (Exception e) { said = "FAILED: " + e.Message; } });
        t.SetApartmentState(ApartmentState.MTA); t.Start(); t.Join(); return said;
    }
    static string Run(int pid, string path, int maxSeconds) {
        var prm = new Params { Type = 1, Pid = (uint)pid, Mode = 0 };
        IntPtr mem = Marshal.AllocHGlobal(Marshal.SizeOf(prm)); Marshal.StructureToPtr(prm, mem, false);
        var pv = new PropVariant { vt = 65, cb = Marshal.SizeOf(prm), data = mem };
        var iid = typeof(IAudioClient).GUID; var h = new Handler(); IOperation op;
        ActivateAudioInterfaceAsync("VAD\\Process_Loopback", ref iid, ref pv, h, out op);
        if (!h.done.WaitOne(5000)) return "no answer from Windows"; Marshal.ThrowExceptionForHR(h.hr);
        var client = (IAudioClient)h.it;
        var f = new Wave { tag = 3, ch = 2, rate = Rate, bytes = Rate * 8, align = 8, bits = 32, cb = 0 };
        client.Initialize(0, 0x20000 | 0x40000 | 0x80000000, 2000000, 0, ref f, IntPtr.Zero);
        var ev = new AutoResetEvent(false); client.SetEventHandle(ev.SafeWaitHandle.DangerousGetHandle());
        var ig = typeof(ICapture).GUID; object o; client.GetService(ref ig, out o); var cap = (ICapture)o;
        var proc = Process.GetProcessById(pid); long wall; long t0 = 0, frames = 0; var buf = new byte[0];
        using (var file = new FileStream(path, FileMode.Create)) {
            file.Write(new byte[44], 0, 44); client.Start(); var clock = Stopwatch.StartNew();
            while (!proc.HasExited && clock.Elapsed.TotalSeconds < maxSeconds) {
                ev.WaitOne(200); uint next; cap.GetNextPacketSize(out next);
                while (next > 0) {
                    IntPtr data; uint n, flags; ulong pos, qpc;
                    if (cap.GetBuffer(out data, out n, out flags, out pos, out qpc) != 0) break;
                    if (t0 == 0) { t0 = (long)qpc; GetSystemTimePreciseAsFileTime(out wall);
                        long late = (long)(Stopwatch.GetTimestamp() * (1e7 / Stopwatch.Frequency)) - t0;
                        File.WriteAllText(path + ".start", ((wall - late - 116444736000000000L) / 1e7).ToString("F3", System.Globalization.CultureInfo.InvariantCulture)); }
                    long gap = (long)(((long)qpc - t0) / 1e7 * Rate) - frames;      // the program played nothing: silence in its place
                    if (gap > Rate / 50) { file.Write(new byte[gap * 8], 0, (int)(gap * 8)); frames += gap; }
                    int bytes = (int)n * 8; if (buf.Length < bytes) buf = new byte[bytes];
                    if ((flags & 2) != 0) Array.Clear(buf, 0, bytes); else Marshal.Copy(data, buf, 0, bytes);
                    file.Write(buf, 0, bytes); frames += n; cap.ReleaseBuffer(n); cap.GetNextPacketSize(out next);
                }
            }
            client.Stop(); uint size = (uint)Math.Min(frames * 8, uint.MaxValue - 44); file.Position = 0; var w = new BinaryWriter(file);
            w.Write(0x46464952u); w.Write(size + 36); w.Write(0x45564157u); w.Write(0x20746d66u); w.Write(16u); w.Write((ushort)3); w.Write((ushort)2);
            w.Write((uint)Rate); w.Write((uint)Rate * 8); w.Write((ushort)8); w.Write((ushort)32); w.Write(0x61746164u); w.Write(size); w.Flush();
        }
        return string.Format("{0:F1} s of sound", frames / (double)Rate);
    }
}
'@
if (-not $Id) {
    $until = (Get-Date).AddSeconds($WaitSeconds)
    while (-not $Id -and (Get-Date) -lt $until) {
        $Id = Get-Process WowClient64 -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Profile\*" } | Select-Object -First 1 -ExpandProperty Id
        if (-not $Id) { Start-Sleep -Milliseconds 500 }
    }
    if (-not $Id) { 'record: no client came'; exit 1 }
}
"record: $([ClientSound]::Record($Id, $Out, $MaxSeconds)) -> $Out"
