// Daytona Reborn: relay for network games (Cloudflare Worker + Durable Object).
//
// Players whose router lets nobody in still meet here: every game connects
// out to the relay (a WebSocket over HTTPS), nothing to open on the router.
// One party = one Durable Object (its room), named after the party code.
// The relay is a pipe: the host's game keeps doing the work (lobby, version
// check, the ring); the relay only carries bytes between the host and each
// guest.
//
//   wss://<relay>/v1/room/<ROOM>?role=host    the host's game (one per room)
//   wss://<relay>/v1/room/<ROOM>?role=guest   each guest (up to 7)
//
// Host <-> relay: binary messages, each a run of records
//   [type u8][channel u8][length u16 little-endian][payload]
//   type 0 data, 1 a guest arrived (channel), 2 a guest left / close it.
// Guest <-> relay: the raw bytes of its connection to the host.
//
// Close codes: 4001 the room already has a host, 4004 no host for this code,
// 4003 room full, 4000 the host left.
//
// Billing (Workers Free): each incoming WebSocket message counts (1/20 of a
// request), outgoing ones are free; the games send at most one message per
// frame. The Hibernation API keeps an empty room from costing duration.

const DATA = 0, OPEN = 1, CLOSE = 2;
const MAX_GUESTS = 7;
const INVITE = 3, ANNOUNCE = 4, POSTED = 5, POST_FAILED = 6, ADMISSION = 7;
const COURSES = ["Beginner", "Dinosaur Canyon", "Expert"];
const publicChannel = env => /^https:\/\/discord\.com\/channels\/\d+\/\d+$/.test(env.DISCORD_CHANNEL_URL || "");
function invitationPage(id, open, french) {
  const title = french ? "Invitation à une course Daytona" : "Daytona race invitation";
  const label = french ? "Rejoindre la course" : "Join the race";
  const closed = french ? "Cette course ne prend plus de joueurs." : "This race is no longer accepting players.";
  const help = french ? "Si votre navigateur le demande, choisissez « Ouvrir Daytona Reborn »." : "If your browser asks, choose Open Daytona Reborn.";
  const body = open ? `<a href="daytona-reborn://room/${id}">${label}</a><p>${help}</p>` : `<p>${closed}</p>`;
  return new Response(`<!doctype html><html lang="${french ? "fr" : "en"}"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>${title}</title><style>body{font:1.15rem system-ui;color:#f4f8ff;background:#102334;max-width:32rem;margin:15vh auto;padding:1.5rem}a{display:inline-block;padding:.8rem 1.2rem;background:#a4fff1;color:#123;border-radius:.35rem;font-weight:650}</style><main><h1>${title}</h1>${body}</main></html>`, {
    status: open ? 200 : 410,
    headers: { "Content-Type": "text/html; charset=utf-8", "Cache-Control": "no-store", "Referrer-Policy": "no-referrer" },
  });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/community" && publicChannel(env)) return Response.redirect(env.DISCORD_CHANNEL_URL, 302);
    const invitation = url.pathname.match(/^\/(join|v1\/invite)\/([a-f0-9]{96})$/i);
    if (invitation) {
      if (request.method !== "GET") return new Response(null, { status: 405 });
      let id;
      try { id = env.ROOMS.idFromString(invitation[2].slice(0, 64)); }
      catch { return new Response("Unknown invitation", { status: 404 }); }
      if (invitation[1] === "v1/invite" && (url.searchParams.get("role") !== "guest" || request.headers.get("Upgrade") !== "websocket"))
        return new Response(null, { status: 400 });
      return env.ROOMS.get(id).fetch(request);
    }
    const m = url.pathname.match(/^\/v1\/room\/([0-9A-Z]{4,32})$/);
    if (!m) {
      if (url.pathname === "/" || url.pathname === "/v1") return new Response("Daytona Reborn relay\n");
      return new Response("not found\n", { status: 404 });
    }
    if (request.headers.get("Upgrade") !== "websocket") return new Response("WebSocket expected\n", { status: 426 });
    const role = url.searchParams.get("role");
    if (role !== "host" && role !== "guest") return new Response("role?\n", { status: 400 });
    const room = env.ROOMS.get(env.ROOMS.idFromName(m[1]));
    return room.fetch(request);
  },
};

function record(type, ch, payload) {
  const n = payload ? payload.byteLength : 0;
  const out = new Uint8Array(4 + n);
  out[0] = type;
  out[1] = ch;
  out[2] = n & 255;
  out[3] = n >> 8;
  if (n) out.set(payload, 4);
  return out;
}

function concat(parts) {
  let n = 0;
  for (const p of parts) n += p.byteLength;
  const out = new Uint8Array(n);
  let o = 0;
  for (const p of parts) out.set(p, o), (o += p.byteLength);
  return out;
}

export class Room {
  constructor(ctx, env) {
    this.ctx = ctx;
    this.env = env;
  }

  host() {
    return this.ctx.getWebSockets("host")[0];
  }

  guest(ch) {
    return this.ctx.getWebSockets("g" + ch)[0];
  }

  async fetch(request) {
    const url = new URL(request.url);
    const inviteRoute = url.pathname.startsWith("/join/") || url.pathname.startsWith("/v1/invite/");
    const token = inviteRoute ? url.pathname.split("/").pop() : "";
    const hostInfo = inviteRoute && this.host()?.deserializeAttachment();
    const active = hostInfo && hostInfo.token === token && hostInfo.open;
    if (url.pathname.startsWith("/join/")) {
      const open = active && this.ctx.getWebSockets().length <= MAX_GUESTS;
      const french = /^fr/i.test(request.headers.get("Accept-Language") || "");
      return invitationPage(token, open, french);
    }
    const role = url.searchParams.get("role");
    const pair = new WebSocketPair();
    const [client, server] = Object.values(pair);
    if (role === "host") {
      if (this.host()) return this.refuse(pair, 4001, "room taken");
      this.ctx.acceptWebSocket(server, ["host"]);
      const token = this.ctx.id.toString() + crypto.randomUUID().replaceAll("-", "");
      server.serializeAttachment({ host: true, origin: url.origin, announced: false, open: true, token });
      const discord = publicChannel(this.env) && this.env.DISCORD_WEBHOOK_URL && this.env.DISCORD_LIMIT;
      server.send(record(INVITE, discord ? 1 : 0, new TextEncoder().encode(token)));
    } else {
      const host = this.host();
      if (!host || (inviteRoute && !active)) return this.refuse(pair, 4004, "no such party");
      let ch = 0;
      for (let c = 1; c <= MAX_GUESTS && !ch; ++c) if (!this.guest(c)) ch = c;
      if (!ch) return this.refuse(pair, 4003, "room full");
      this.ctx.acceptWebSocket(server, ["g" + ch]);
      server.serializeAttachment({ ch });
      host.send(record(OPEN, ch));
    }
    return new Response(null, { status: 101, webSocket: client });
  }

  refuse(pair, code, why) {
    const [client, server] = Object.values(pair);
    server.accept();
    server.close(code, why);
    return new Response(null, { status: 101, webSocket: client });
  }

  async webSocketMessage(ws, message) {
    if (typeof message === "string") return; // binary only
    const data = new Uint8Array(message);
    const who = ws.deserializeAttachment() || {};
    if (who.host) {
      // records: one message per guest, in order
      const out = new Map();
      for (let o = 0; o + 4 <= data.length; ) {
        const type = data[o], ch = data[o + 1], n = data[o + 2] | (data[o + 3] << 8);
        const payload = data.subarray(o + 4, o + 4 + n);
        o += 4 + n;
        if (type === ADMISSION && n === 1) {
          const host = ws.deserializeAttachment();
          host.open = payload[0] === 1;
          ws.serializeAttachment(host);
          continue;
        }
        if (type === ANNOUNCE && ch === 0 && n === 1) {
          await this.announce(ws, payload[0]);
          continue;
        }
        const g = this.guest(ch);
        if (!g) continue;
        if (type === DATA) {
          if (!out.has(ch)) out.set(ch, []);
          out.get(ch).push(payload);
        } else if (type === CLOSE) {
          if (out.has(ch)) g.send(concat(out.get(ch))), out.delete(ch);
          g.close(1000, "closed by the host");
        }
      }
      for (const [ch, parts] of out) this.guest(ch)?.send(concat(parts));
    } else {
      const host = this.host();
      if (!host) return ws.close(4000, "the host left");
      const parts = [];
      for (let o = 0; o < data.length; o += 65535) parts.push(record(DATA, who.ch, data.subarray(o, o + 65535)));
      host.send(concat(parts));
    }
  }

  async announce(ws, course) {
    const host = ws.deserializeAttachment();
    if (!host.host || !host.open || course >= COURSES.length || !publicChannel(this.env) || !this.env.DISCORD_WEBHOOK_URL || !this.env.DISCORD_LIMIT)
      return ws.send(record(POST_FAILED, 0));
    if (host.announced) return ws.send(record(POSTED, 0));
    if (host.posting) return;
    host.posting = true;
    ws.serializeAttachment(host);
    let sent = false;
    try {
      const limit = await this.env.DISCORD_LIMIT.limit({ key: "race-invitations" });
      if (limit.success) {
        const invite = host.origin + "/join/" + host.token;
        const content = [
          `**Daytona Reborn · ${COURSES[course]}**`,
          "A race is open. Follow the link to open the game and join the lobby.",
          "Une course est ouverte. Clique sur le lien pour lancer le jeu et rejoindre la salle d’attente.",
          `[Join the race / Rejoindre la course](${invite})`,
        ].join("\n");
        const response = await fetch(this.env.DISCORD_WEBHOOK_URL, {
          method: "POST", headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ content, allowed_mentions: { parse: [] } }),
        });
        sent = response.ok;
      }
    } catch {}
    ws.serializeAttachment({ ...ws.deserializeAttachment(), posting: false, announced: sent });
    ws.send(record(sent ? POSTED : POST_FAILED, 0));
  }

  async webSocketClose(ws, code) {
    this.gone(ws);
  }

  async webSocketError(ws) {
    this.gone(ws);
  }

  gone(ws) {
    const who = ws.deserializeAttachment() || {};
    if (who.host) {
      for (const g of this.ctx.getWebSockets()) if (g !== ws) g.close(4000, "the host left");
    } else if (who.ch) {
      try {
        this.host()?.send(record(CLOSE, who.ch));
      } catch {}
    }
    try {
      ws.close(1000, "bye");
    } catch {}
  }
}
