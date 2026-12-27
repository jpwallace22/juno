import { readFileSync } from "node:fs";
import { cloudflareTest } from "@cloudflare/vitest-plugin";
import { defineConfig } from "vitest/config";

// Runs the Worker and its Durable Object in the real Workers runtime (workerd), locally.
// Storage is isolated per test file.
export default defineConfig({
  plugins: [
    cloudflareTest({
      wrangler: { configPath: "./wrangler.jsonc" },
      miniflare: {
        bindings: {
          HUB_TOKEN: "test-hub-token",
          APP_TOKEN: "test-app-token",
          VAN_TOKEN: "test-van-token",
          // Push, against a fake Apple (test/push.test.ts). The key is a throwaway made for the tests.
          APNS_KEY: readFileSync(new URL("./test/fixtures/test-only-apns-key.p8", import.meta.url), "utf8"),
          APNS_KEY_ID: "TESTKEY123",
          APNS_TEAM_ID: "TESTTEAM12",
          APNS_TOPIC: "com.example.juno",
          APNS_HOST: "https://apns.test",
        },
      },
      remoteBindings: false,
    }),
  ],
});
