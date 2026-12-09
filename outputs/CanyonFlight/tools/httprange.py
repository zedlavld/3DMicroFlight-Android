"""Seekable read-only file over HTTPS Range requests (Python TLS, keep-alive,
1 MB block cache), for rasterio.open(url, opener=...)."""
import http.client, io, ssl, threading, urllib.parse
# The system trust store (on this PC it also holds the antivirus' TLS-scanning root).
CONTEXT = ssl.create_default_context()
BLOCK = 1 << 20


class RangeFile(io.RawIOBase):
    def __init__(self, url, cache):
        self.url = url; u = urllib.parse.urlsplit(url); self.host = u.netloc; self.path = u.path + ('?' + u.query if u.query else '')
        self.pos = 0; self.cache = cache; self.conn = None; self.size = None; self.lock = threading.Lock()
        self.size = self._length()

    def _request(self, headers, method='GET'):
        for attempt in range(4):
            try:
                if self.conn is None:
                    self.conn = http.client.HTTPSConnection(self.host, context=CONTEXT, timeout=120)
                self.conn.request(method, self.path, headers=headers)
                r = self.conn.getresponse(); data = r.read()
                if r.status >= 400:
                    raise IOError(f'HTTP {r.status} for {self.path[:80]}')
                return r, data
            except (http.client.HTTPException, OSError):
                try: self.conn.close()
                except Exception: pass
                self.conn = None
                if attempt == 3: raise

    def _length(self):
        r, _ = self._request({'Range': 'bytes=0-0'})
        return int(r.getheader('Content-Range').split('/')[1])

    def _block(self, index):
        key = (self.url.split('?')[0], index)
        b = self.cache.get(key)
        if b is None:
            start = index * BLOCK; end = min(self.size, start + BLOCK) - 1
            _, b = self._request({'Range': f'bytes={start}-{end}'}); self.cache[key] = b
        return b

    def readable(self): return True
    def seekable(self): return True
    def tell(self): return self.pos

    def seek(self, offset, whence=0):
        self.pos = offset if whence == 0 else self.pos + offset if whence == 1 else self.size + offset
        return self.pos

    def read(self, n=-1):
        with self.lock:
            if n is None or n < 0: n = self.size - self.pos
            n = max(0, min(n, self.size - self.pos)); out = bytearray()
            while n > 0:
                i, o = divmod(self.pos, BLOCK); b = self._block(i); chunk = b[o:o + n]
                out += chunk; self.pos += len(chunk); n -= len(chunk)
                if not chunk: break
            return bytes(out)

    def readinto(self, buf):
        d = self.read(len(buf)); buf[:len(d)] = d; return len(d)

    def close(self):
        try:
            if self.conn: self.conn.close()
        finally:
            super().close()


class BlockCache(dict):
    """Bounded cache of blocks shared by the files of one tile."""
    def __init__(self, limit=512):
        super().__init__(); self.limit = limit; self.order = []
    def __setitem__(self, k, v):
        if k not in self:
            self.order.append(k)
            if len(self.order) > self.limit: super().pop(self.order.pop(0), None)
        super().__setitem__(k, v)


def opener_for(cache):
    def opener(path, mode='rb'):
        return RangeFile(path, cache)
    return opener
