import assert from "node:assert/strict";
import { test } from "node:test";
import { Room } from "./src/index.js";

test("only the host can announce, one message in the configured channel", async () => {
  const token = "a".repeat(96);
  const replies = [];
  let state = { host: true, token, origin: "https://relay.example", open: true };
  const ws = {
    deserializeAttachment: () => ({ ...state }),
    serializeAttachment: next => { state = next; },
    send: bytes => replies.push(bytes[0]),
  };
  const env = {
    DISCORD_CHANNEL_URL: "https://discord.com/channels/1/2",
    DISCORD_WEBHOOK_URL: "https://webhook.invalid/test",
    DISCORD_LIMIT: { limit: async () => ({ success: true }) },
  };
  const room = new Room({}, env);
  const originalFetch = globalThis.fetch;
  let posts = 0;
  try {
    globalThis.fetch = async (url, init) => {
      assert.equal(url, env.DISCORD_WEBHOOK_URL);
      const message = JSON.parse(init.body);
      assert.ok(message.content.includes("Beginner"));
      assert.match(message.content, /join the lobby/);
      assert.match(message.content, /rejoindre la salle d’attente/);
      assert.ok(message.content.includes(`[Join the race / Rejoindre la course](${state.origin}/join/${token})`));
      assert.deepEqual(message.allowed_mentions.parse, []);
      ++posts;
      return new Response(null, { status: 204 });
    };
    await room.announce(ws, 0);
    await room.announce(ws, 0);
    assert.deepEqual(replies, [5, 5]);
    assert.equal(posts, 1);
    state = { ...state, host: false, announced: false };
    await room.announce(ws, 0);
    assert.equal(replies.at(-1), 6);
    assert.equal(posts, 1);
    state.host = true;
    env.DISCORD_LIMIT.limit = async () => ({ success: false });
    await room.announce(ws, 0);
    assert.equal(replies.at(-1), 6);
    assert.equal(posts, 1);
  } finally {
    globalThis.fetch = originalFetch;
  }
});
