import { cloudflareTest } from "@cloudflare/vitest-plugin";
import { defineConfig } from "vitest/config";

// Runs the Worker and its Durable Object in the real Workers runtime (workerd), locally.
// Storage is isolated per test file.
export default defineConfig({
  plugins: [
    cloudflareTest({
      wrangler: { configPath: "./wrangler.jsonc" },
      miniflare: { bindings: { HUB_TOKEN: "test-hub-token", APP_TOKEN: "test-app-token" } },
      remoteBindings: false,
    }),
  ],
});
