#!/usr/bin/env node
// Tiny App Store Connect API client: node tools/asc.mjs GET "/v1/apps?filter[bundleId]=..." | POST/PATCH <path> '<json>'
import { createSign, createPrivateKey } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { homedir } from 'node:os'
const cfg = Object.fromEntries(readFileSync(`${homedir()}/.appstoreconnect/config`, 'utf8').split('\n')
  .map(l => l.replace(/^export\s+/, '').match(/^(\w+)=["']?([^"'\s]+)/)).filter(Boolean).map(m => [m[1], m[2]]))
const b64 = o => Buffer.from(JSON.stringify(o)).toString('base64url')
const now = Math.floor(Date.now() / 1000)
const head = `${b64({ alg: 'ES256', kid: cfg.KEY_ID, typ: 'JWT' })}.${b64({ iss: cfg.ISSUER_ID, iat: now, exp: now + 600, aud: 'appstoreconnect-v1' })}`
const key = createPrivateKey(readFileSync(`${homedir()}/.appstoreconnect/private_keys/AuthKey_${cfg.KEY_ID}.p8`))
const token = `${head}.${createSign('SHA256').update(head).sign({ key, dsaEncoding: 'ieee-p1363' }).toString('base64url')}`
const [method = 'GET', path, body] = process.argv.slice(2)
const res = await fetch('https://api.appstoreconnect.apple.com' + path, {
  method, headers: { Authorization: `Bearer ${token}`, 'Content-Type': 'application/json' }, body })
console.log(res.status)
console.log(await res.text())
