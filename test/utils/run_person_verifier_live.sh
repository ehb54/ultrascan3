#!/usr/bin/env bash
# Run test_us_person_verifier_live against a throwaway MariaDB with PAM, which
# is removed on exit. Nothing is downloaded: the image must already be present.
#
#   US3_SQL_REPO=/path/to/us3_sql test/utils/run_person_verifier_live.sh
#
# The image is MariaDB with SSSD set up as admin/pam/pam_no_ad describes, a
# /etc/pam.d/mariadb service, a Linux user "pamuser", and an entrypoint that
# starts sssd.
# Optional: US3_SQL_REF (origin/main), US3_PAM_IMAGE (us-pam-mariadb:1182),
# US3_PAM_PASSWORD (that user's password), US3_BUILD_DIR.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
build=${US3_BUILD_DIR:-$root/build/macos-release-qt6}
repo=${US3_SQL_REPO:?set US3_SQL_REPO to a us3_sql clone}
ref=${US3_SQL_REF:-origin/main}
image=${US3_PAM_IMAGE:-us-pam-mariadb:1182}
pam_pw=${US3_PAM_PASSWORD:-pam-linux-pw}

test_bin=$(find "$build" -type f -name test_us_utils_db -perm -u+x | head -1)
setup_bin=$(find "$build" -type f -name test_us_database_setup_live -perm -u+x | head -1)
[[ -n $test_bin && -n $setup_bin ]] || { echo "Build first: scripts/build.sh TEST" >&2; exit 1; }

work=$(mktemp -d)
name=us3-verify-live-$$
cleanup() {
  docker rm -f -v "$name" >/dev/null 2>&1 || true
  rm -rf "$work"
}
trap cleanup EXIT

mkdir "$work/sql" "$work/certs"
git -C "$repo" archive "$ref" | tar -x -C "$work/sql"
echo "Schema: us3_sql $(git -C "$repo" rev-parse --short "$ref"), server image $image"

(
  cd "$work/certs"
  openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=us3 test CA" -keyout ca-key.pem -out ca.pem
  openssl req -newkey rsa:2048 -nodes -subj "/CN=127.0.0.1" -keyout key.pem -out server.csr
  openssl x509 -req -days 2 -in server.csr -CA ca.pem -CAkey ca-key.pem -CAcreateserial -out cert.pem
  chmod 644 ./*.pem
) >/dev/null 2>&1
chmod 755 "$work" "$work/certs" "$work/sql"

database=uslims3_verifytest
root_pw=$(openssl rand -hex 12)
shared_pw=$(openssl rand -hex 12)
admin_pw=$(openssl rand -hex 12)
alice_pw=$(openssl rand -hex 12)
bob_pw=$(openssl rand -hex 12)

docker run -d --pull=never --name "$name" -p 127.0.0.1::3306 \
  -e MARIADB_ROOT_PASSWORD="$root_pw" -e MARIADB_DATABASE="$database" \
  -v "$work/certs:/certs:ro" -v "$work/sql:/sql:ro" \
  "$image" mariadbd --lc-messages=fr_FR --ssl-ca=/certs/ca.pem --ssl-cert=/certs/cert.pem --ssl-key=/certs/key.pem --general-log=1 --log-output=TABLE >/dev/null

sql() { docker exec -i -w /sql -e MYSQL_PWD="$root_pw" "$name" mariadb -uroot "$@"; }

# The image's setup server does not listen on TCP; wait for the real one.
for _ in $(seq 60); do
  sql -h127.0.0.1 --protocol=tcp -e 'SELECT 1' >/dev/null 2>&1 && break
  sleep 1
done

sql "$database" < "$work/sql/us3.sql" >/dev/null
sql "$database" < "$work/sql/us3_procedures.sql" >/dev/null

# Alice and Bob share one database login, which can only run procedures. Pat
# has a login of their own that the server checks through PAM.
sql "$database" <<SQL
INSTALL SONAME 'auth_pam';
CREATE USER 'us3php'@'%' IDENTIFIED BY '$shared_pw';
GRANT EXECUTE ON $database.* TO 'us3php'@'%';
CREATE USER 'pamuser'@'%' IDENTIFIED VIA pam USING 'mariadb';
GRANT EXECUTE ON $database.* TO 'pamuser'@'%';
CREATE USER 'testadmin'@'%' IDENTIFIED BY '$admin_pw';
GRANT ALL ON $database.* TO 'testadmin'@'%';
GRANT SELECT ON mysql.general_log TO 'testadmin'@'%';
INSERT INTO people
 (personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM, authenticatePAM)
VALUES
 ('aaaaaaaa-0000-0000-0000-000000000001', 'Alice', 'Shared', 'alice@example.invalid', MD5('$alice_pw'), 1, 2, 'NONE', 'alice', 0),
 ('bbbbbbbb-0000-0000-0000-000000000002', 'Bob', 'Shared', 'bob@example.invalid', MD5('$bob_pw'), 1, 2, 'NONE', 'bob', 0),
 ('cccccccc-0000-0000-0000-000000000003', 'Test', 'Admin', 'admin@example.invalid', MD5('$admin_pw'), 1, 4, 'NONE', 'testperson', 0),
 ('dddddddd-0000-0000-0000-000000000004', 'Pat', 'Pam', 'pat@example.invalid', MD5(UUID()), 1, 2, 'NONE', 'pamuser', 1);
SQL

port=$(docker port "$name" 3306/tcp | head -1 | sed 's/.*://')
export US3_VERIFY_DB_HOST=127.0.0.1:$port US3_VERIFY_DB_NAME=$database
export US3_VERIFY_SHARED_USER=us3php US3_VERIFY_SHARED_PASSWORD=$shared_pw
export US3_VERIFY_ADMIN_USER=testadmin US3_VERIFY_ADMIN_PASSWORD=$admin_pw
export US3_VERIFY_ALICE_PASSWORD=$alice_pw US3_VERIFY_BOB_PASSWORD=$bob_pw
export US3_VERIFY_PAM_USER=pamuser US3_VERIFY_PAM_PASSWORD=$pam_pw
export US3_VERIFY_PAM_INSTANCE=127.0.0.1:$port/$database
US3_VERIFY_PAM_PERSON_ID=$(sql -N "$database" -e "SELECT personID FROM people WHERE userNamePAM = 'pamuser'")
export US3_VERIFY_PAM_PERSON_ID

# Stands in for a keychain or secrets manager: <which> <server/database> <account>
cat >"$work/secrets" <<'SH'
#!/bin/sh
case "$1:$3" in
  database:us3php) printf '%s\n' "$US3_VERIFY_SHARED_PASSWORD" ;;
  database:pamuser) printf '%s\n' "$US3_VERIFY_PAM_PASSWORD" ;;
  person:alice@example.invalid) printf '%s\n' "$US3_VERIFY_ALICE_PASSWORD" ;;
  person:pat@example.invalid) ;;
  *) exit 1 ;;
esac
SH
chmod 700 "$work/secrets"
export US3_VERIFY_SECRET_COMMAND=$work/secrets

status=0
# No terminal input: a PAM prompt must fail rather than wait.
"$test_bin" --gtest_filter='PersonVerifierLive.*:DirectoryLive.*' </dev/null >"$work/output" 2>&1 || status=1

echo "--- Database Setup without a master password" >>"$work/output"
"$setup_bin" </dev/null >>"$work/output" 2>&1 || status=1

echo "--- stopping the PAM backend" >>"$work/output"
docker exec "$name" sh -c 'kill $(cat /var/run/sssd.pid)'
sleep 2
US3_VERIFY_PAM_STOPPED=1 "$test_bin" --gtest_filter='PersonVerifierLive.NeverConfirmsWhilePamIsDown' \
  </dev/null >>"$work/output" 2>&1 || status=1
cat "$work/output"

for secret in "$alice_pw" "$bob_pw" "$shared_pw" "$pam_pw" synthetic-master; do
  if grep -qF -- "$secret" "$work/output"; then
    echo "FAIL: a password appears in the test output" >&2
    exit 1
  fi
done
echo "No password appears in the test output."
exit $status
