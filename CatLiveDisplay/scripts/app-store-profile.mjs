import {createHash, createPrivateKey, sign} from 'node:crypto';
import {readFile, writeFile} from 'node:fs/promises';

const [bundle, certificateSHA, output] = process.argv.slice(2);
const {ASC_KEY_ID, ASC_ISSUER_ID, ASC_KEY_PATH} = process.env;
const encode = object => Buffer.from(JSON.stringify(object)).toString('base64url');
const now = Math.floor(Date.now() / 1000);
const message = encode({alg:'ES256', kid:ASC_KEY_ID, typ:'JWT'}) + '.'
  + encode({iss:ASC_ISSUER_ID, iat:now, exp:now + 300, aud:'appstoreconnect-v1'});
const key = createPrivateKey(await readFile(ASC_KEY_PATH));
const jwt = message + '.' + sign('sha256', Buffer.from(message), {
  key, dsaEncoding:'ieee-p1363'
}).toString('base64url');
const apple = 'https://api.appstoreconnect.apple.com';
async function request(path, method = 'GET', body) {
  const url = new URL(path, apple);
  if (url.origin !== apple) throw Error('Unexpected App Store Connect API host');
  const response = await fetch(url, {
    method, headers:{authorization:'Bearer ' + jwt, 'content-type':'application/json'},
    body: body && JSON.stringify(body), signal:AbortSignal.timeout(30000)
  });
  const result = await response.json();
  if (!response.ok) {
    const error = result.errors?.map(({code, detail}) => [code, detail].filter(Boolean).join(' ')).join('; ');
    throw Error(method + ' ' + url.pathname + ' HTTP ' + response.status + ': ' + (error || 'Apple API error'));
  }
  return result;
}
async function* list(path) {
  while (path) {
    const page = await request(path);
    yield* page.data;
    path = page.links?.next;
  }
}
const apps = await request('/v1/apps?' + new URLSearchParams({'filter[bundleId]':bundle}));
if (!certificateSHA) {
  if (apps.data.length === 1) {
    process.stdout.write(apps.data[0].attributes.bundleId);
    process.exit(0);
  }
  const matching = [];
  for await (const app of list('/v1/apps?limit=200')) {
    if (app.attributes.name?.trim().toLowerCase() === 'catlive display') matching.push(app);
  }
  if (matching.length !== 1) throw Error('CatLive Display não aparece como um registro único para esta chave do App Store Connect.');
  process.stdout.write(matching[0].attributes.bundleId);
  process.exit(0);
}
if (apps.data.length !== 1) throw Error('Registro indisponível no App Store Connect para ' + bundle);

const bundleIDs = await request('/v1/bundleIds?' + new URLSearchParams({'filter[identifier]':bundle}));
if (bundleIDs.data.length !== 1) throw Error('App ID indisponível para ' + bundle);
const bundleID = bundleIDs.data[0].id;
const certificates = '/v1/certificates?' + new URLSearchParams({
  'filter[certificateType]':'DISTRIBUTION,IOS_DISTRIBUTION', limit:'200'
});
let certificate;
for await (const entry of list(certificates)) {
  const {certificateContent} = entry.attributes;
  if (certificateContent && createHash('sha1').update(Buffer.from(certificateContent,'base64'))
    .digest('hex').toUpperCase() === certificateSHA) {
    certificate = entry;
    break;
  }
}
if (!certificate) throw Error('Certificado de distribuição do apploja ausente na equipe Apple.');

let profile;
for await (const entry of list('/v1/bundleIds/' + bundleID + '/profiles?limit=200')) {
  const {profileType, profileState, expirationDate} = entry.attributes;
  if (profileType !== 'IOS_APP_STORE' || profileState !== 'ACTIVE' || new Date(expirationDate).getTime() <= Date.now()) continue;
  const related = await request('/v1/profiles/' + entry.id + '/certificates');
  if (related.data.some(item => item.id === certificate.id)) {
    profile = (await request('/v1/profiles/' + entry.id)).data;
    break;
  }
}
if (!profile) {
  const suffix = certificateSHA.slice(0, 8);
  profile = (await request('/v1/profiles', 'POST', {data:{
    type:'profiles',
    attributes:{name:'CatLive Display App Store ' + suffix + ' ' + new Date().toISOString().slice(0, 10), profileType:'IOS_APP_STORE'},
    relationships:{
      bundleId:{data:{type:'bundleIds',id:bundleID}},
      certificates:{data:[{type:'certificates',id:certificate.id}]}
    }
  }})).data;
}
if (!profile.attributes.profileContent) throw Error('A Apple não retornou o conteúdo do perfil.');
await writeFile(output, Buffer.from(profile.attributes.profileContent, 'base64'), {mode:0o600});
