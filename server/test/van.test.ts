import { describe, expect, it } from "vitest";
import { request, VAN } from "./helpers";

const post = (body: unknown) => request("/van", { method: "POST", body: JSON.stringify(body) }, VAN);

describe("POST /van, the trial of its two-line answer", () => {
  it("sends the first line at once and the second later", async () => {
    const res = await post({ id: "3FA9C1D2-0E1D", do: "try", waitMs: 400 });
    const reader = res.body!.pipeThrough(new TextDecoderStream()).getReader();
    const start = Date.now();
    expect((await reader.read()).value).toBe('{"t":"vanTaken","id":"3FA9C1D2-0E1D"}\n');
    expect(Date.now() - start).toBeLessThan(300);
    expect((await reader.read()).value).toBe('{"t":"vanAck","id":"3FA9C1D2-0E1D","ok":true}\n');
    expect(Date.now() - start).toBeGreaterThanOrEqual(350);
    expect((await reader.read()).done).toBe(true);
  });

  it("takes nothing that could mean the real van", async () => {
    for (const what of ["lock", "unlock", "start", "stop", "", undefined]) {
      expect((await post({ id: "a", do: what })).status).toBe(400);
    }
    expect((await request("/van", { method: "POST", body: "not json" }, VAN)).status).toBe(400);
  });
});
