// Fetch portable WinLibs MinGW-w64 toolchains (MSVCRT builds) used by build.ps1.
// Usage: node tools/fetch_toolchains.mjs [x64|x86|all]
import https from 'node:https';
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const DOWNLOADS = path.join(ROOT, 'tools', 'downloads');
const TOOLS = path.join(ROOT, 'tools');
const api = 'https://api.github.com/repos/brechtsanders/winlibs_mingw/releases?per_page=30';

function getJson(url) {
  return new Promise((resolve, reject) => {
    https.get(url, { headers: { 'User-Agent': 'WifiPasswordTool-build' } }, (res) => {
      if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location) {
        res.resume();
        resolve(getJson(res.headers.location));
        return;
      }
      if (res.statusCode !== 200) {
        reject(new Error(`HTTP ${res.statusCode} for ${url}`));
        res.resume();
        return;
      }
      let body = '';
      res.setEncoding('utf8');
      res.on('data', (chunk) => (body += chunk));
      res.on('end', () => resolve(JSON.parse(body)));
    }).on('error', reject);
  });
}

function getText(url, redirects = 0) {
  return new Promise((resolve, reject) => {
    https.get(url, { headers: { 'User-Agent': 'WifiPasswordTool-build' } }, (res) => {
      if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location && redirects < 6) {
        res.resume();
        resolve(getText(res.headers.location, redirects + 1));
        return;
      }
      if (res.statusCode !== 200) {
        res.resume();
        reject(new Error(`HTTP ${res.statusCode} for ${url}`));
        return;
      }
      let body = '';
      res.setEncoding('utf8');
      res.on('data', (chunk) => (body += chunk));
      res.on('end', () => resolve(body));
    }).on('error', reject);
  });
}

function requestOnce(url, dest, label, redirects = 0) {
  return new Promise((resolve, reject) => {
    const existing = fs.existsSync(dest) ? fs.statSync(dest).size : 0;
    const headers = { 'User-Agent': 'WifiPasswordTool-build' };
    if (existing > 0) headers.Range = `bytes=${existing}-`;
    https.get(url, { headers }, (res) => {
      if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location && redirects < 6) {
        res.resume();
        resolve(requestOnce(res.headers.location, dest, label, redirects + 1));
        return;
      }
      if (res.statusCode === 416) {
        res.resume();
        resolve();
        return;
      }
      if (res.statusCode !== 200 && res.statusCode !== 206) {
        res.resume();
        reject(new Error(`HTTP ${res.statusCode} for ${url}`));
        return;
      }
      const append = existing > 0 && res.statusCode === 206;
      const total = Number(
        res.headers['content-range']?.split('/')[1] ||
          res.headers['content-length'] || 0,
      );
      let received = append ? existing : 0;
      let lastReport = 0;
      const out = fs.createWriteStream(dest, { flags: append ? 'a' : 'w' });
      res.on('data', (chunk) => {
        received += chunk.length;
        const now = Date.now();
        if (now - lastReport > 2000) {
          lastReport = now;
          const pct = total ? ((received / total) * 100).toFixed(1) : '?';
          process.stdout.write(`[${label}] ${pct}% ${(received / 1048576).toFixed(1)} MiB\n`);
        }
      });
      res.pipe(out);
      out.on('finish', () => out.close(resolve));
      res.on('error', (err) => { out.destroy(); reject(err); });
    }).on('error', reject);
  });
}

async function download(url, dest, label, expected) {
  for (let attempt = 1; attempt <= 6; attempt++) {
    try {
      await requestOnce(url, dest, label);
      const actual = fs.statSync(dest).size;
      if (!expected || actual === expected) {
        console.log(`[${label}] saved ${actual} bytes to ${dest}`);
        return;
      }
      console.log(`[${label}] incomplete ${actual}/${expected}, retrying...`);
    } catch (err) {
      console.log(`[${label}] attempt ${attempt} failed: ${err.message}`);
    }
    await new Promise((resolve) => setTimeout(resolve, 1500 * attempt));
  }
  throw new Error(`[${label}] download failed after retries`);
}

async function sha256(file) {
  return new Promise((resolve, reject) => {
    const hash = crypto.createHash('sha256');
    fs.createReadStream(file)
      .on('data', (d) => hash.update(d))
      .on('end', () => resolve(hash.digest('hex')))
      .on('error', reject);
  });
}

async function main() {
  const which = (process.argv[2] || 'all').toLowerCase();
  fs.mkdirSync(DOWNLOADS, { recursive: true });
  const releases = await getJson(api);
  for (const [arch, pattern] of [
    ['x64', /^winlibs-x86_64-posix-seh-gcc-.*-mingw-w64msvcrt-.*\.7z$/i],
    ['x86', /^winlibs-i686-posix-dwarf-gcc-.*-mingw-w64msvcrt-.*\.7z$/i],
  ]) {
    if (which !== 'all' && which !== arch) continue;
    let asset;
    for (const release of releases) {
      asset = release.assets.find((a) => pattern.test(a.name) && !/llvm/i.test(a.name));
      if (asset) break;
    }
    if (!asset) throw new Error(`No MSVCRT ${arch} 7z asset found`);
    const archive = path.join(DOWNLOADS, asset.name);
    console.log(`[${arch}] ${asset.name} (${(asset.size / 1048576).toFixed(1)} MiB)`);
    if (!fs.existsSync(archive) || fs.statSync(archive).size !== asset.size) {
      await download(asset.browser_download_url, archive, arch, asset.size);
    }
    const checksumUrl = asset.browser_download_url + '.sha256';
    const expected = await getText(checksumUrl)
      .then((text) => text.trim().split(/\s+/)[0])
      .catch((e) => {
        console.warn(`[${arch}] checksum unavailable: ${e.message}`);
        return '';
      });
    if (expected) {
      const actual = await sha256(archive);
      if (actual.toLowerCase() !== expected.toLowerCase()) {
        throw new Error(`[${arch}] SHA256 mismatch: expected ${expected}, got ${actual}`);
      }
      console.log(`[${arch}] SHA256 OK ${actual}`);
    }
    const destDir = path.join(TOOLS, `mingw-${arch}`);
    const prefix = arch === 'x86' ? 'mingw32' : 'mingw64';
    if (!fs.existsSync(path.join(destDir, prefix, 'bin', 'g++.exe'))) {
      fs.mkdirSync(destDir, { recursive: true });
      const sevenZip = path.join(TOOLS, '7zr.exe');
      if (!fs.existsSync(sevenZip)) {
        console.log('[7zr] downloading standalone extractor...');
        await download('https://www.7-zip.org/a/7zr.exe', sevenZip, '7zr', 0);
      }
      console.log(`[${arch}] extracting...`);
      const r = spawnSync(sevenZip, ['x', archive, `-o${destDir}`, '-y'], {
        stdio: 'inherit',
      });
      if (r.status !== 0) throw new Error(`7zr extraction failed (${r.status})`);
    }
    console.log(`[${arch}] ready: ${path.join(destDir, prefix, 'bin')}`);
  }
}

main().catch((err) => {
  console.error(err.stack || err.message);
  process.exit(1);
});
