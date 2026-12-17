// Pages advanced mode. Only the production environment receives credentials.
const assets = new Set(['/', '/index.html', '/room.jpg', '/style.css', '/app.js']);
const headers = {
  'Cache-Control': 'private, no-store',
  'Content-Security-Policy': "default-src 'self'; style-src 'self' 'unsafe-inline'; connect-src 'self' wss://sleepaware-panel.sleepaware-cloud.workers.dev wss://sleepaware.pages.dev; frame-ancestors 'none'; base-uri 'none'; object-src 'none'",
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
    if (url.pathname === '/api/live' && env.LIVE && env.CONTROL_TOKEN) {
      const origin=request.headers.get('Origin');
      if ((origin && origin!==url.origin) || request.headers.get('Upgrade')?.toLowerCase()!=='websocket')
        return new Response(null,{status:403,headers});
      return env.LIVE.fetch('https://live/watch',{headers:{
        Upgrade:'websocket',Authorization:'Bearer '+env.CONTROL_TOKEN
      }});
    }
    if (url.pathname === '/api/read' && env.LIVE && env.CONTROL_TOKEN && request.method==='GET') {
      const r=await env.LIVE.fetch('https://live/read'+url.search,{headers:{Authorization:'Bearer '+env.CONTROL_TOKEN}});
      return new Response(r.body,{status:r.status,headers:{...headers,'Content-Type':'application/json'}});
    }
    if (url.pathname === '/api/display' && env.CONTROL_TOKEN) {
      const post = request.method === 'POST';
      if (request.method !== 'GET' && !post) return new Response(null,{status:405,headers});
      if (post && (request.headers.get('X-SleepAware') !== '1' ||
          (request.headers.has('Origin') && request.headers.get('Origin') !== url.origin) ||
          Number(request.headers.get('Content-Length') ?? 999)>128))
        return new Response(null,{status:403,headers});
      try {
        const payload=post ? await request.text() : undefined;
        if(env.LIVE) {
          const live=await env.LIVE.fetch(post?'https://live/command':'https://live/state',{
            method:request.method,body:payload,headers:{Authorization:'Bearer '+env.CONTROL_TOKEN,'Content-Type':'application/json'}
          });
          if(live.status!==503) return Response.json(await live.json(),{status:live.status,headers});
        }
        const upstream = await (env.API || globalThis).fetch('https://sleepaware-api.sleepaware-cloud.workers.dev/v1/display',{
          method:request.method, redirect:'manual', body:payload,
          headers:{Authorization:'Bearer '+env.CONTROL_TOKEN,'Content-Type':'application/json'}
        });
        return Response.json(await upstream.json(),{status:upstream.status,headers});
      } catch { return new Response(null,{status:502,headers}); }
    }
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
