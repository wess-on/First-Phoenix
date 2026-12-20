# Выводит на экран главное окно процесса Discord (развернуть из трея или из свёрнутого состояния).
# Вызывается лаунчером: powershell -File showwin.ps1 -ProcId <PID главного процесса>.
# Окно ищется среди окон ТОЛЬКО этого процесса (класс Chrome_WidgetWin_1, не подчинённое, с заголовком):
# служебные скрытые окна Chromium заголовка не имеют, поэтому не затрагиваются.
# Печатает число окон, которые после показа видимы (0 = окна ещё нет или Windows не дала показать: лаунчер повторит).
param([int]$ProcId)
Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public class LssWin {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint cmd);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowTextLength(IntPtr h);
  public static int Show(uint pid) {
    int ok = 0;
    EnumWindows((h, l) => {
      uint p; GetWindowThreadProcessId(h, out p);
      if (p != pid) return true;
      var cls = new StringBuilder(64); GetClassName(h, cls, 64);
      if (cls.ToString() != "Chrome_WidgetWin_1") return true;
      if (GetWindow(h, 4) != IntPtr.Zero) return true;      // GW_OWNER: подчинённые окна пропускаем
      if (GetWindowTextLength(h) == 0) return true;
      if (IsIconic(h)) ShowWindow(h, 9);                    // SW_RESTORE: из свёрнутого (возвращает прежнее состояние, в т.ч. развёрнутое)
      ShowWindow(h, 5);                                     // SW_SHOW: из скрытого в трее (текущий размер не меняется)
      SetForegroundWindow(h);
      if (IsWindowVisible(h) && !IsIconic(h)) ok++;
      return true;
    }, IntPtr.Zero);
    return ok;           // сколько окон после показа действительно видимы и не свёрнуты
  }
}
"@
[Console]::Out.WriteLine([LssWin]::Show([uint32]$ProcId))
