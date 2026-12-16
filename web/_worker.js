// Pages advanced mode. Only the production environment receives credentials.
const assets = new Set(['/', '/index.html', '/room.jpg', '/style.css', '/app.js']);
const headers = {
  'Cache-Control': 'private, no-store',
  'Content-Security-Policy': "default-src 'self'; frame-ancestors 'none'; base-uri 'none'; object-src 'none'",
  'X-Content-Type-Options': 'nosniff',
  'Referrer-Policy': 'no-referrer',
  'Cross-Origin-Resource-Policy': 'same-origin'
};

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.protocol !== 'https:' || !env.PANEL_PASSWORD || !env.READ_TOKEN)
      return new Response(null, {status:503, headers});
    const expected = 'Basic ' + btoa('samet:' + env.PANEL_PASSWORD);
    const actual = request.headers.get('Authorization') || '';
    const enc = new TextEncoder();
    const a = enc.encode(actual), b = enc.encode(expected);
    if (a.length !== b.length || !crypto.subtle.timingSafeEqual(a, b))
      return new Response('Giriş gerekli', {status:401, headers:{
        ...headers, 'WWW-Authenticate':'Basic realm="SleepAware"'
      }});
    if (request.method !== 'GET' && request.method !== 'HEAD')
      return new Response(null, {status:405, headers});
    try {
      if (url.pathname === '/api/latest') {
        const result = await (env.API || globalThis).fetch('https://sleepaware-api.sleepaware-cloud.workers.dev/v1/measurements/latest', {
          headers:{Authorization:'Bearer ' + env.READ_TOKEN}, redirect:'manual',
          signal:AbortSignal.timeout(8000)
        });
        if (!result.ok) return new Response(null, {status:502, headers});
        const {measurement, ageSeconds, stale} = await result.json();
        return Response.json({measurement, ageSeconds, stale}, {headers});
      }
      if (!assets.has(url.pathname)) return new Response(null, {status:404, headers});
      const file = await env.ASSETS.fetch(new Request(url.origin + url.pathname));
      const response = new Response(file.body, file);
      for (const [key,value] of Object.entries(headers)) response.headers.set(key,value);
      return response;
    } catch {
      return new Response(null, {status:502, headers});
    }
  }
};
