// Assinatura da versão Mac (Mac Catalyst) para a App Store, via App Store Connect API.
//   profile <bundle> <sha1 do certificado Apple Distribution> <saída>
//     Baixa (ou cria) o perfil MAC_CATALYST_APP_STORE ligado a esse certificado.
//   installer <csr.pem> <saída.cer>
//     Cria um certificado Mac Installer Distribution para a chave do CSR e
//     imprime o id. A chave existe só no runner: revogue no fim do job.
//   revoke <id>
// Usa ASC_KEY_ID, ASC_ISSUER_ID e ASC_KEY_PATH.
import {createHash, createPrivateKey, sign} from 'node:crypto';
import {readFile, writeFile} from 'node:fs/promises';

const [command, ...args] = process.argv.slice(2);
const {ASC_KEY_ID, ASC_ISSUER_ID, ASC_KEY_PATH} = process.env;
if (!ASC_KEY_ID || !ASC_ISSUER_ID || !ASC_KEY_PATH) throw Error('Defina ASC_KEY_ID, ASC_ISSUER_ID e ASC_KEY_PATH.');
const encode = object => Buffer.from(JSON.stringify(object)).toString('base64url');
const now = Math.floor(Date.now() / 1000);
const message = encode({alg:'ES256', kid:ASC_KEY_ID, typ:'JWT'}) + '.'
  + encode({iss:ASC_ISSUER_ID, iat:now, exp:now + 900, aud:'appstoreconnect-v1'});
const jwt = message + '.' + sign('sha256', Buffer.from(message), {
  key:createPrivateKey(await readFile(ASC_KEY_PATH)), dsaEncoding:'ieee-p1363'
}).toString('base64url');
const apple = 'https://api.appstoreconnect.apple.com';

async function request(path, method = 'GET', body) {
  const url = new URL(path, apple);
  if (url.origin !== apple) throw Error('Host inesperado da App Store Connect API');
  const response = await fetch(url, {
    method, headers:{authorization:'Bearer ' + jwt, 'content-type':'application/json'},
    body:body && JSON.stringify(body), signal:AbortSignal.timeout(30000)
  });
  if (response.status === 204) return {};
  const result = await response.json();
  if (!response.ok) {
    const error = result.errors?.map(({code, detail}) => [code, detail].filter(Boolean).join(' ')).join('; ');
    throw Error(method + ' ' + url.pathname + ' HTTP ' + response.status + ': ' + (error || 'erro da Apple'));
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

async function profile(bundle, certificateSHA, output) {
  const bundleIDs = await request('/v1/bundleIds?' + new URLSearchParams({'filter[identifier]':bundle}));
  const bundleID = bundleIDs.data.find(item => item.attributes.identifier === bundle)?.id;
  if (!bundleID) throw Error('App ID indisponível para ' + bundle);
  let certificate;
  for await (const entry of list('/v1/certificates?' + new URLSearchParams({'filter[certificateType]':'DISTRIBUTION', limit:'200'}))) {
    const content = entry.attributes.certificateContent;
    if (content && createHash('sha1').update(Buffer.from(content, 'base64')).digest('hex').toUpperCase() === certificateSHA) {
      certificate = entry;
      break;
    }
  }
  if (!certificate) throw Error('O certificado Apple Distribution do secret não aparece na equipe Apple.');
  let found;
  for await (const entry of list('/v1/bundleIds/' + bundleID + '/profiles?limit=200')) {
    const {profileType, profileState, expirationDate} = entry.attributes;
    if (profileType !== 'MAC_CATALYST_APP_STORE' || profileState !== 'ACTIVE' || new Date(expirationDate) <= new Date()) continue;
    const related = await request('/v1/profiles/' + entry.id + '/certificates');
    if (related.data.some(item => item.id === certificate.id)) {
      found = (await request('/v1/profiles/' + entry.id)).data;
      break;
    }
  }
  found ??= (await request('/v1/profiles', 'POST', {data:{
    type:'profiles',
    attributes:{name:'Bronze Keys Mac App Store ' + certificateSHA.slice(0, 8), profileType:'MAC_CATALYST_APP_STORE'},
    relationships:{
      bundleId:{data:{type:'bundleIds', id:bundleID}},
      certificates:{data:[{type:'certificates', id:certificate.id}]}
    }
  }})).data;
  if (!found.attributes.profileContent) throw Error('A Apple não retornou o conteúdo do perfil.');
  await writeFile(output, Buffer.from(found.attributes.profileContent, 'base64'), {mode:0o600});
}

async function installer(csrPath, output) {
  const csrContent = (await readFile(csrPath, 'utf8')).replace(/-----[^-]+-----/g, '').replace(/\s+/g, '');
  const created = (await request('/v1/certificates', 'POST', {data:{
    type:'certificates', attributes:{certificateType:'MAC_INSTALLER_DISTRIBUTION', csrContent}
  }})).data;
  await writeFile(output, Buffer.from(created.attributes.certificateContent, 'base64'), {mode:0o600});
  process.stdout.write(created.id);
}

if (command === 'profile' && args.length === 3) await profile(...args);
else if (command === 'installer' && args.length === 2) await installer(...args);
else if (command === 'revoke' && args.length === 1) await request('/v1/certificates/' + encodeURIComponent(args[0]), 'DELETE');
else throw Error('Uso: mac-app-store-signing.mjs profile|installer|revoke ...');
