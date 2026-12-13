// ISO download with resume (HTTP Range into <file>.part) and sha256 check against the published
// checksum file. A finished, verified download is reused when the wizard runs again.
using System;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Threading;
using System.Threading.Tasks;
using DelayOS.Setup.Core;

namespace DelayOS.Setup.Platform;

public readonly record struct Progress(long Done, long Total, double BytesPerSec, string Text);

public static class Downloader
{
    static readonly HttpClient Http = MakeClient();

    static HttpClient MakeClient()
    {
        var h = new HttpClientHandler { AllowAutoRedirect = true, MaxAutomaticRedirections = 10, AutomaticDecompression = DecompressionMethods.None };
        var c = new HttpClient(h) { Timeout = Timeout.InfiniteTimeSpan };
        c.DefaultRequestHeaders.UserAgent.ParseAdd("DelayOS-Setup/" + AppInfo.Version);
        return c;
    }

    public static async Task<string> GetTextAsync(string url, CancellationToken ct)
    {
        Log.Write("받기: " + url);
        using var cts = CancellationTokenSource.CreateLinkedTokenSource(ct);
        cts.CancelAfter(TimeSpan.FromSeconds(60));
        var s = await Http.GetStringAsync(url, cts.Token);
        return s.Length > 100_000 ? s[..100_000] : s;
    }

    /// <summary>Downloads <paramref name="url"/> to <paramref name="dest"/>, resuming <c>dest.part</c>.</summary>
    public static async Task DownloadAsync(string url, string dest, IProgress<Progress> progress, CancellationToken ct)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
        string part = dest + ".part";
        int attempt = 0;
        while (true)
        {
            try
            {
                await OnceAsync(url, part, progress, ct);
                File.Move(part, dest, true);
                Log.Write($"내려받기 완료: {dest} ({new FileInfo(dest).Length} 바이트)");
                return;
            }
            catch (OperationCanceledException) when (ct.IsCancellationRequested) { Log.Write("내려받기를 멈췄습니다 (이어받기 가능)"); throw; }
            catch (Exception e) when (e is IOException or HttpRequestException or TaskCanceledException && attempt < 6)
            {
                attempt++;
                Log.Write($"내려받기 오류, {attempt}번째 다시 시도: {e.Message}");
                progress.Report(new Progress(0, 0, 0, $"연결이 끊겨 다시 시도합니다 ({attempt}/6)…"));
                await Task.Delay(TimeSpan.FromSeconds(Math.Min(30, 3 * attempt)), ct);
            }
        }
    }

    static async Task OnceAsync(string url, string part, IProgress<Progress> progress, CancellationToken ct)
    {
        long have = File.Exists(part) ? new FileInfo(part).Length : 0;
        using var req = new HttpRequestMessage(HttpMethod.Get, url);
        if (have > 0) req.Headers.Range = new RangeHeaderValue(have, null);
        using var resp = await Http.SendAsync(req, HttpCompletionOption.ResponseHeadersRead, ct);
        if (resp.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable && have > 0)
        {
            Log.Write("서버가 남은 부분이 없다고 응답했습니다: 이미 다 받은 것으로 봅니다");
            return;
        }
        if (resp.StatusCode == HttpStatusCode.NotFound)
            throw new InvalidDataException("서버에 ISO가 없습니다(404). 설정의 주소를 확인하거나 가지고 있는 ISO 파일을 고르세요: " + url);
        resp.EnsureSuccessStatusCode();
        bool resumed = resp.StatusCode == HttpStatusCode.PartialContent;
        if (!resumed && have > 0) { Log.Write("서버가 이어받기를 지원하지 않아 처음부터 받습니다"); have = 0; }
        long total = resumed ? have + (resp.Content.Headers.ContentLength ?? 0) : resp.Content.Headers.ContentLength ?? 0;
        Log.Write($"내려받기: {url} 크기 {total} 바이트{(resumed ? $", {have} 바이트부터 이어받기" : "")}");
        await using var src = await resp.Content.ReadAsStreamAsync(ct);
        await using var dst = new FileStream(part, resumed ? FileMode.Append : FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20, true);
        var buf = new byte[1 << 20];
        long done = have, lastBytes = have;
        var sw = System.Diagnostics.Stopwatch.StartNew();
        double bps = 0;
        int n;
        while ((n = await src.ReadAsync(buf, ct)) > 0)
        {
            await dst.WriteAsync(buf.AsMemory(0, n), ct);
            done += n;
            if (sw.ElapsedMilliseconds >= 500)
            {
                double inst = (done - lastBytes) / sw.Elapsed.TotalSeconds;
                bps = bps == 0 ? inst : bps * 0.8 + inst * 0.2;
                lastBytes = done; sw.Restart();
                progress.Report(new Progress(done, total, bps, ""));
            }
        }
        if (total > 0 && done != total) throw new IOException($"받은 크기({done})가 예상({total})과 다릅니다.");
        progress.Report(new Progress(done, total, bps, ""));
    }

    public static async Task<string> Sha256Async(string file, IProgress<Progress>? progress, CancellationToken ct, HashAlgorithmName? alg = null)
    {
        using var h = IncrementalHash.CreateHash(alg ?? HashAlgorithmName.SHA256);
        await using var fs = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20, true);
        var buf = new byte[4 << 20];
        long done = 0, total = fs.Length;
        var sw = System.Diagnostics.Stopwatch.StartNew();
        int n;
        while ((n = await fs.ReadAsync(buf, ct)) > 0)
        {
            h.AppendData(buf, 0, n);
            done += n;
            if (sw.ElapsedMilliseconds > 300) { sw.Restart(); progress?.Report(new Progress(done, total, 0, "")); }
        }
        progress?.Report(new Progress(total, total, 0, ""));
        return Convert.ToHexString(h.GetHashAndReset()).ToLowerInvariant();
    }

    /// <summary>Downloads the ISO (or reuses a complete earlier download) and checks it against the published sha256.</summary>
    public static async Task<string> GetVerifiedIsoAsync(SetupConfig cfg, string dir, IProgress<Progress> dl, IProgress<Progress> hash, CancellationToken ct)
    {
        string sums = await GetTextAsync(cfg.Sha256Url, ct);
        string want = Checksums.Find(sums, cfg.IsoFileName)
                      ?? throw new InvalidDataException("체크섬 파일에서 " + cfg.IsoFileName + "의 sha256을 찾지 못했습니다.");
        Log.Write($"공개된 sha256: {want}");
        string dest = Path.Combine(dir, cfg.IsoFileName);
        string okMark = dest + ".verified";
        if (File.Exists(dest) && File.Exists(okMark) && File.ReadAllText(okMark).Trim() == want)
        {
            Log.Write("이미 받아서 확인한 ISO를 씁니다: " + dest);
            return dest;
        }
        if (File.Exists(dest))
        {
            // A whole file without the mark: an earlier run that ended between the rename and the mark,
            // or (in "ISO만 내려받기", where the folder is the user's own) a file of that name the user
            // already had. It used to be turned into the ".part" of this download (replacing a real
            // partial download), "resumed", failed its checksum and was deleted. Now: used when it is
            // the published ISO, otherwise kept under another name.
            string have = await Sha256Async(dest, hash, ct);
            if (have == want)
            {
                Log.Write("이미 있는 ISO가 공개된 sha256과 같아 그대로 씁니다: " + dest);
                File.WriteAllText(okMark, want);
                return dest;
            }
            string keep = dest + $".{DateTime.Now:yyyyMMdd-HHmmss}.old";
            File.Move(dest, keep);
            Log.Write($"같은 이름의 다른 파일이 있어 이름을 바꿔 두었습니다: {keep}");
        }
        await DownloadAsync(cfg.IsoUrl, dest, dl, ct);
        string got = await Sha256Async(dest, hash, ct);
        Log.Write($"받은 ISO의 sha256: {got}");
        if (got != want)
        {
            File.Delete(dest);
            throw new InvalidDataException("받은 ISO의 sha256이 공개된 값과 다릅니다. 파일을 지웠습니다. 다시 시도하세요.");
        }
        File.WriteAllText(okMark, want);
        return dest;
    }
}
