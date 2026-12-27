// Ram's cloud, and nothing about Juno: signs in, sends a command to the van, and asks how it went. There's no public
// interface; this follows py-uconnect 1.0.6, which works with this van (docs/DEVICES.md, "The van's locks and engine").
//
// Only `AwsV4Signer` from aws4fetch: its client's own `fetch` sends again on an error, and a second unlock could come
// after a lock (`task lint:rules`).

import { AwsV4Signer } from "aws4fetch";

export type Do = "lock" | "unlock" | "start" | "stop";
const COMMAND: Record<Do, string> = { lock: "RDL", unlock: "RDU", start: "REON", stop: "REOFF" };

export type RamEnv = { RAM_EMAIL?: string; RAM_PASSWORD?: string; RAM_PIN?: string; RAM_HOST?: string };

/// Kept between commands, so most don't wait for a sign-in. `until` and `pinUntil`: Unix milliseconds.
export type Session = {
  uid: string;
  vin: string;
  sdp: string;
  keyId: string;
  secret: string;
  token: string;
  until: number;
  pinToken?: string;
  pinUntil?: number;
};

/// `down`: not reached, or no use. `sign-in`: the email, password or PIN refused. `refused`: a clear no to a command.
/// `unsure`: a command that may have got there. The message goes in the log: the step and the status, never what Ram
/// said or the address, which hold the account and the VIN.
export class RamError extends Error {
  constructor(
    readonly kind: "down" | "sign-in" | "refused" | "unsure",
    message: string,
  ) {
    super(message);
  }
}

const REQUEST_MS = 10_000;
const KEEP_MS = 2 * 60_000; // a sign-in with less than this left isn't used: a command and its result take 90 s
// The keys of Ram's own web page: the same for everyone.
const LOGIN_KEY = "3_7YjzjoSb7dYtCP5-D6FhPsCciggJFvM14hNPvXN9OsIiV1ujDqa4fNltDJYnHawO";
const API_KEY = "OgNqp2eAv84oZvMrXPIzP8mR8a6d9bVm1aaH9LqU";
const PIN_KEY = "fNQO6NjR1N6W0E5A6sTzR3YY4JGbuPv48Nj9aZci";
const REGION = "us-east-1";
const AGENT =
  "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0.0.0 Safari/537.36";
const LOGIN_FORM = {
  targetEnv: "jssdk",
  loginMode: "standard",
  sdk: "js_latest",
  authMode: "cookie",
  sdkBuild: "12234",
  format: "json",
  APIKey: LOGIN_KEY,
};
// The login's codes for wrong details: a wrong email or password, a disabled account, one locked after too many tries.
const WRONG_DETAILS = [403042, 403041, 403120];
const FAILED = ["failure", "failed", "error", "rejected"];

type Json = Record<string, unknown>;
type Answer = { status: number; body: Json };

const headers = (key: string): Record<string, string> => ({
  "User-Agent": AGENT,
  "Content-Type": "application/json",
  "x-clientapp-name": "CWP",
  "x-clientapp-version": "1.0",
  "x-originator-type": "web",
  clientrequestid: crypto.randomUUID().replaceAll("-", "").toUpperCase().slice(0, 16),
  "x-api-key": key,
  locale: "en_us",
});

function text(v: unknown, what: string): string {
  if (typeof v !== "string" || !v) throw new RamError("down", `Ram's answer had no ${what}`);
  return v;
}

export class Ram {
  private hosts: { login: string; token: string; cognito: string; api: string; pin: string };

  constructor(
    private env: RamEnv,
    private kept: { get(): Session | null; put(s: Session | null): void },
  ) {
    const at = (real: string) => env.RAM_HOST ?? real;
    this.hosts = {
      login: at("https://login-us.ramtrucks.com"),
      token: at("https://authz.sdpr-02.fcagcv.com"),
      cognito: at("https://cognito-identity.us-east-1.amazonaws.com"),
      api: at("https://channels.sdpr-02.fcagcv.com"),
      pin: at("https://mfa.fcl-02.fcagcv.com"),
    };
  }

  /// Everything a command needs, before it's sent: a sign-in, the vehicle and the PIN's token.
  async ready(): Promise<Session> {
    if (!this.env.RAM_EMAIL || !this.env.RAM_PASSWORD || !this.env.RAM_PIN)
      throw new RamError("sign-in", "RAM_EMAIL, RAM_PASSWORD or RAM_PIN isn't set");
    let s = this.kept.get();
    if (!s || s.until - Date.now() < KEEP_MS) {
      s = await this.signIn(this.env.RAM_EMAIL, this.env.RAM_PASSWORD);
      this.kept.put(s);
    }
    if (!s.pinToken || (s.pinUntil ?? 0) - Date.now() < REQUEST_MS) {
      s = { ...s, ...(await this.checkPin(s, this.env.RAM_PIN)) };
      this.kept.put(s);
    }
    return s;
  }

  /// Sends the command. One request, whatever comes back. Returns Ram's id for it.
  async send(s: Session, what: Do): Promise<string> {
    let a: Answer;
    try {
      a = await this.signed(s, "command", this.hosts.api, `/v1/accounts/${s.uid}/vehicles/${s.vin}/remote/`, API_KEY, {
        command: COMMAND[what],
        pinAuth: s.pinToken,
      });
    } catch (e) {
      throw new RamError("unsure", e instanceof RamError ? e.message : "the command's request failed");
    }
    if (a.status >= 400 && a.status < 500) {
      if (a.status === 401 || a.status === 403) this.kept.put(null); // or the next would fail the same way
      throw new RamError("refused", `Ram answered ${a.status} to the command`);
    }
    if (a.status !== 200 && a.status !== 202) throw new RamError("unsure", `Ram answered ${a.status} to the command`);
    const status = String(a.body.responseStatus ?? a.body.requestStatus ?? "").toLowerCase();
    if (FAILED.includes(status)) throw new RamError("refused", `Ram answered "${status}" to the command`);
    if (typeof a.body.correlationId !== "string" || !a.body.correlationId)
      throw new RamError("unsure", "Ram gave the command no id");
    return a.body.correlationId;
  }

  /// How it went, so far. `limitMs`: the most this question may take.
  async result(s: Session, id: string, limitMs: number): Promise<"pending" | "done" | "refused"> {
    const path = `/v1/accounts/${s.uid}/vehicles/${s.vin}/remote/${id}/status/`;
    const a = await this.signed(s, "result", this.hosts.api, path, API_KEY, undefined, limitMs);
    if (a.status !== 200) throw new RamError("down", `Ram answered ${a.status} when asked how it went`);
    const status = String(a.body.responseStatus ?? "").toLowerCase();
    if (status === "success") return "done";
    return FAILED.includes(status) ? "refused" : "pending";
  }

  // ---- Signing in: five requests, then the vehicle

  private async signIn(email: string, password: string): Promise<Session> {
    const cookies = new Map<string, string>();
    const login = async (step: string, form: Record<string, string>, get = false): Promise<Json> => {
      const body = new URLSearchParams(form);
      const h = { "User-Agent": AGENT, Cookie: [...cookies].map(([k, v]) => `${k}=${v}`).join("; ") };
      const url = `${this.hosts.login}/${step}`;
      const a = await this.ask(
        step,
        get ? new Request(`${url}?${body}`, { headers: h }) : new Request(url, { method: "POST", headers: h, body }),
        cookies,
      );
      const code = Number(a.body.errorCode ?? 0);
      if (WRONG_DETAILS.includes(code)) throw new RamError("sign-in", `Ram refused the email or password (${code})`);
      if (a.status !== 200 || code) throw new RamError("down", `Ram answered ${a.status}, code ${code}, at ${step}`);
      return a.body;
    };
    await login("accounts.webSdkBootstrap", { apiKey: LOGIN_KEY }, true);
    const account = await login("accounts.login", {
      ...LOGIN_FORM,
      loginID: email,
      password,
      sessionExpiration: "300",
      include: "profile,data,emails,subscriptions,preferences",
    });
    const uid = text(account.UID, "account");
    const jwt = await login("accounts.getJWT", {
      ...LOGIN_FORM,
      login_token: text((account.sessionInfo as Json | undefined)?.login_token, "login token"),
      fields: "profile.firstName,profile.lastName,profile.email,country,locale,data.disclaimerCodeGSDP",
    });
    const identity = await this.good(
      "token",
      new Request(`${this.hosts.token}/v2/cognito/identity/token`, {
        method: "POST",
        headers: headers(API_KEY),
        body: JSON.stringify({ gigya_token: text(jwt.id_token, "JWT") }),
      }),
    );
    const aws = await this.good(
      "credentials",
      new Request(`${this.hosts.cognito}/`, {
        method: "POST",
        headers: {
          "Content-Type": "application/x-amz-json-1.1",
          "X-Amz-Target": "AWSCognitoIdentityService.GetCredentialsForIdentity",
        },
        body: JSON.stringify({
          IdentityId: text(identity.IdentityId, "identity"),
          Logins: { "cognito-identity.amazonaws.com": text(identity.Token, "identity token") },
        }),
      }),
    );
    const c = (aws.Credentials ?? {}) as Json;
    const s: Session = {
      uid,
      vin: "",
      sdp: "",
      keyId: text(c.AccessKeyId, "key"),
      secret: text(c.SecretKey, "secret"),
      token: text(c.SessionToken, "session"),
      until: Number(c.Expiration) * 1000 || 0,
    };
    const list = await this.signed(
      s,
      "vehicles",
      this.hosts.api,
      `/v4/accounts/${uid}/vehicles/?stage=ALL&sdp=ALL&brand=ALL`,
      API_KEY,
    );
    const van = ((Array.isArray(list.body.vehicles) ? list.body.vehicles : []) as Json[])[0];
    if (list.status !== 200 || !van) throw new RamError("down", `Ram answered ${list.status} with no vehicle`);
    return { ...s, vin: text(van.vin, "VIN"), sdp: typeof van.sdp === "string" && van.sdp ? van.sdp : "ignite" };
  }

  private async checkPin(s: Session, pin: string): Promise<{ pinToken: string; pinUntil: number }> {
    const path = `/v1/accounts/${s.uid}/${s.sdp}/pin/authenticate/`;
    const a = await this.signed(s, "the PIN", this.hosts.pin, path, PIN_KEY, { pin: btoa(pin) });
    if (a.status >= 400 && a.status < 500 && a.status !== 429) {
      this.kept.put(null); // it may be the sign-in that's no good: the next tap starts from nothing
      throw new RamError("sign-in", `Ram answered ${a.status} to the PIN`);
    }
    if (a.status !== 200) throw new RamError("down", `Ram answered ${a.status} to the PIN`);
    // `expiry` is how long it lasts, in milliseconds
    return { pinToken: text(a.body.token, "PIN token"), pinUntil: Date.now() + (Number(a.body.expiry) || 0) };
  }

  // ---- Requests

  private async good(step: string, request: Request): Promise<Json> {
    const a = await this.ask(step, request);
    if (a.status !== 200) throw new RamError("down", `Ram answered ${a.status} at ${step}`);
    return a.body;
  }

  /// A request to Ram's own interface, signed as AWS wants it. A `POST` if there's a body.
  private async signed(
    s: Session,
    step: string,
    host: string,
    path: string,
    key: string,
    json?: Json,
    limitMs = REQUEST_MS,
  ): Promise<Answer> {
    const {
      method,
      url,
      headers: signedHeaders,
      body,
    } = await new AwsV4Signer({
      method: json ? "POST" : "GET",
      url: host + path,
      headers: headers(key),
      ...(json ? { body: JSON.stringify(json) } : {}),
      accessKeyId: s.keyId,
      secretAccessKey: s.secret,
      sessionToken: s.token,
      service: "execute-api",
      region: REGION,
    }).sign();
    return this.ask(step, new Request(url, { method, headers: signedHeaders, body }), undefined, limitMs);
  }

  /// Sends it once, only to the host asked: a redirect isn't followed, so it can't take the password elsewhere.
  private async ask(
    step: string,
    request: Request,
    cookies?: Map<string, string>,
    limitMs = REQUEST_MS,
  ): Promise<Answer> {
    const limit = new AbortController();
    const timer = setTimeout(() => limit.abort(new DOMException("", "TimeoutError")), limitMs);
    try {
      const r = await fetch(request, { redirect: "manual", signal: limit.signal });
      for (const c of cookies ? r.headers.getSetCookie() : []) {
        const [, k, v] = /^([^=;]+)=([^;]*)/.exec(c) ?? [];
        if (k) cookies?.set(k, v ?? "");
      }
      const said = await r.text();
      let body: unknown = null;
      try {
        body = JSON.parse(said);
      } catch {
        // not JSON: the status decides
      }
      return { status: r.status, body: body && typeof body === "object" ? (body as Json) : {} };
    } catch (e) {
      const late = e instanceof Error && e.name === "TimeoutError";
      throw new RamError(
        "down",
        late ? `Ram didn't answer in ${limitMs / 1000} s at ${step}` : `no connection to Ram at ${step}`,
      );
    } finally {
      clearTimeout(timer);
    }
  }
}
