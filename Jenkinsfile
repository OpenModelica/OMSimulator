/* OMSimulator is built and tested in GitHub Actions (.github/workflows). The
 * Jenkinsfile only publishes what those workflows built, with the credentials
 * that Jenkins holds:
 *
 * - the packages to build.openmodelica.org/omsimulator: nightly/ for master,
 *   maintenance/* and tags, experimental/pr-<n>/ for pull requests with the
 *   "CI/Upload Artifacts" label,
 * - the documentation to openmodelica.org, for master, maintenance/* and tags,
 * - the pip package to PyPI, by hand with PYPI_RELEASE.
 *
 * Other pull requests do nothing here.
 */
pipeline {
  agent none
  options {
    buildDiscarder(logRotator(numToKeepStr: "100", artifactNumToKeepStr: "5"))
  }
  parameters {
    booleanParam(name: 'UPLOAD_BUILD_OPENMODELICA', defaultValue: false, description: 'On a pull request: upload its packages to build.openmodelica.org/omsimulator/experimental/pr-<n>. The "CI/Upload Artifacts" label does the same.')
    booleanParam(name: 'PYPI_RELEASE', defaultValue: false, description: 'Only upload the pip package of this master commit to PyPI. Its binaries must already be on build.openmodelica.org.')
  }
  stages {
    stage('version') {
      when {
        expression { return params.PYPI_RELEASE }
        beforeAgent true
      }
      agent {
        label 'linux'
      }
      steps {
        script {
          // The build containers have no access to the git reference repository
          // (/var/lib/jenkins/gitcache/OMSimulator.git), so every git command run
          // inside them fails. Resolve the version here, outside of any
          // container, and hand it on via version.txt / env.OMS_VERSION.
          sh 'git fetch --tags'
          def version = sh(returnStdout: true, script: "git describe --tags --abbrev=7 --match='v*.*' --exclude='*-dev' | sed 's/-/.post/'").trim()
          env.OMS_VERSION = version ?: 'unknown'
        }
        echo "OMSimulator version: ${env.OMS_VERSION}"
      }
    }

    stage('upload') {
      when {
        not {
          expression { return params.PYPI_RELEASE }
        }
        beforeAgent true
      }
      parallel {

        stage('upload-doc') {
          when {
            expression { return shouldWeUploadDocs() }
            beforeAgent true
          }
          agent {
            docker {
              image 'docker.openmodelica.org/build-deps:ubuntu-24.04-omsimulator'
              label 'linux'
              alwaysPull true
            }
          }
          steps {
            fetchGitHubArtifacts(['doc'])
            sh 'rm -rf install/share/doc && mkdir -p install/share/doc && unzip -q OMSimulator-doc-*.zip -d install/share/doc'
            sh "test ! -z '${env.GIT_BRANCH}'"
            sh "test ! '${env.GIT_BRANCH}' = 'null'"
            sshPublisher (
              publishers: [
                sshPublisherDesc(
                  configName: 'OMSimulator-doc',
                  transfers: [
                    sshTransfer(execCommand: "rm -rf .tmp/${env.GIT_BRANCH}"),
                    sshTransfer(
                      execCommand: "test ! -z '${env.GIT_BRANCH}' && rm -rf '/var/www/openmodelica.org-documentation/OMSimulator/${env.GIT_BRANCH}' && mkdir -p `dirname '/var/www/openmodelica.org-documentation/OMSimulator/.tmp/${env.GIT_BRANCH}'` && mv '/var/www/openmodelica.org-documentation/OMSimulator/.tmp/${env.GIT_BRANCH}' '/var/www/openmodelica.org-documentation/OMSimulator/${env.GIT_BRANCH}'",
                      remoteDirectory: ".tmp/${env.GIT_BRANCH}",
                      removePrefix: "install/share/doc",
                      sourceFiles: 'install/share/doc/**')
                  ]
                )
              ]
            )
          }
        }

        stage('upload-artifacts') {
          when {
            expression { return shouldWeUploadArtifacts() }
            beforeAgent true
          }
          environment {
            DEPLOYMENT_PREFIX = getDeploymentPrefix()
          }
          agent {
            docker {
              image 'docker.openmodelica.org/build-deps:ubuntu-24.04-omsimulator'
              label 'linux'
              alwaysPull true
            }
          }
          steps {
            // The names of the GitHub artifacts are the directories on the server.
            fetchGitHubArtifacts(['linux-amd64', 'linux-jammy-amd64', 'mingw-ucrt64', 'win-msvc64', 'osx'])
            sh "ls -l OMSimulator-*"
            sshPublisher (
              publishers: [
                sshPublisherDesc(
                  configName: 'OMSimulator',
                  transfers: [
                    sshTransfer(
                      remoteDirectory: "${DEPLOYMENT_PREFIX}linux-amd64/",
                      sourceFiles: 'OMSimulator-linux-amd64-*.tar.gz'),
                    sshTransfer(
                      remoteDirectory: "${DEPLOYMENT_PREFIX}linux-jammy-amd64/",
                      sourceFiles: 'OMSimulator-linux-jammy-amd64-*.tar.gz'),
                    sshTransfer(
                      remoteDirectory: "${DEPLOYMENT_PREFIX}win-mingw-ucrt64/",
                      sourceFiles: 'OMSimulator-mingw-ucrt64-*.zip'),
                    sshTransfer(
                      remoteDirectory: "${DEPLOYMENT_PREFIX}win-msvc64/",
                      sourceFiles: 'OMSimulator-win64-*.zip'),
                    sshTransfer(
                      remoteDirectory: "${DEPLOYMENT_PREFIX}osx/",
                      sourceFiles: 'OMSimulator-osx-*.zip')
                  ]
                )
              ]
            )
          }
        }
      }
    }

    // PyPI only gets an sdist: at install time build_helpers.py downloads the
    // binaries that the regular build of this commit put on build.openmodelica.org.
    stage('pypi-release') {
      when {
        allOf {
          not {
            changeRequest()
          }
          branch 'master'
          expression { return params.PYPI_RELEASE }
        }
        beforeAgent true
      }
      agent {
        docker {
          image 'docker.openmodelica.org/build-deps:ubuntu-24.04-omsimulator'
          label 'linux'
          alwaysPull true
        }
      }
      environment {
        HOME = "/tmp/"
      }
      steps {
        writeVersionFile()
        // Without these archives every pip install of the package would fail.
        sh """
          python3 - <<'EOF'
import sys, urllib.request
version = '${env.OMS_VERSION}'
missing = []
for f in ['linux-amd64/OMSimulator-linux-amd64-' + version + '.tar.gz',
          'linux-jammy-amd64/OMSimulator-linux-jammy-amd64-' + version + '.tar.gz',
          'win-mingw-ucrt64/OMSimulator-mingw-ucrt64-' + version + '.zip',
          'win-msvc64/OMSimulator-win64-' + version + '.zip']:
  try:
    urllib.request.urlopen(urllib.request.Request('https://build.openmodelica.org/omsimulator/nightly/' + f, method='HEAD'))
  except Exception as e:
    missing.append(f + ': ' + str(e))
if missing:
  print('Missing binaries, wait for the regular master build of this commit:')
  print(*missing, sep='; ')
  sys.exit(1)
print('Binaries found for ' + version)
EOF
        """
        // The pip_sdist target checks for the build module at configure time,
        // so CMake has to use the venv that has it.
        sh '''
          set -e
          rm -rf pip-venv build-pip src/pip/install/dist
          python3 -m venv pip-venv
          pip-venv/bin/pip install build twine
          cmake -S . -B build-pip -DOMS_ENABLE_PIP=ON -DPython_EXECUTABLE="$PWD/pip-venv/bin/python"
          cmake --build build-pip --target pip_sdist
          pip-venv/bin/twine check src/pip/install/dist/*
        '''
        archiveArtifacts artifacts: 'src/pip/install/dist/*.tar.gz', fingerprint: true
        withCredentials([string(credentialsId: 'OMSimulator-pypi-token', variable: 'TWINE_PASSWORD')]) {
          sh 'TWINE_USERNAME=__token__ pip-venv/bin/twine upload --non-interactive src/pip/install/dist/*'
        }
      }
    }
  }
}

/* Provide the version to CMake without running git.
 * CMake prefers version.txt over `git describe`, which can't work inside the
 * build containers because the git reference repository they were cloned from
 * isn't visible there.
 */
void writeVersionFile() {
  if (!env.OMS_VERSION) {
    error("env.OMS_VERSION is not set, the 'version' stage has to run before building.")
  }
  writeFile file: 'version.txt', text: "${env.OMS_VERSION}\n"
}

/* Download artifacts of the GitHub Actions runs of this commit into the
 * workspace: of the push runs for a branch or tag, of the pull_request runs
 * for a pull request. Waits until the runs of the workflows that make them
 * have finished.
 */
void fetchGitHubArtifacts(List names) {
  writeFile file: 'fetch-github-artifacts.py', text: fetchGitHubArtifactsScript()
  withCredentials([string(credentialsId: 'OMSimulator-github-actions-read', variable: 'GITHUB_TOKEN')]) {
    withEnv(["OMS_ARTIFACTS=${names.join(' ')}", "OMS_COMMIT=${env.GIT_COMMIT}", "OMS_PR=${env.CHANGE_ID ?: ''}"]) {
      sh 'python3 fetch-github-artifacts.py'
    }
  }
}

// Runs in the build-deps image, which has no GitHub CLI.
String fetchGitHubArtifactsScript() {
  return '''
import io, json, os, sys, time, urllib.error, urllib.request, zipfile

API = "https://api.github.com/repos/OpenModelica/OMSimulator"
# The workflow that makes each artifact.
WORKFLOWS = {
  "linux-amd64": "linux.yml",
  "linux-jammy-amd64": "linux.yml",
  "doc": "linux.yml",
  "mingw-ucrt64": "windows.yml",
  "win-msvc64": "windows.yml",
  "osx": "macos.yml",
}
TIMEOUT = 3 * 60 * 60
token = os.environ["GITHUB_TOKEN"]

def request(url):
  return urllib.request.Request(url, headers={
    "Accept": "application/vnd.github+json",
    "Authorization": "Bearer " + token,
    "X-GitHub-Api-Version": "2022-11-28"})

def api(path):
  with urllib.request.urlopen(request(API + path), timeout=60) as response:
    return json.load(response)

class NoRedirect(urllib.request.HTTPRedirectHandler):
  def redirect_request(self, *args, **kwargs):
    return None

def download(url):
  # The API redirects to a signed URL, which must not get the token.
  try:
    urllib.request.build_opener(NoRedirect).open(request(url), timeout=60)
    sys.exit("No redirect for " + url)
  except urllib.error.HTTPError as error:
    if error.code not in (301, 302, 303, 307, 308):
      raise
    location = error.headers["Location"]
  with urllib.request.urlopen(location, timeout=600) as response:
    return response.read()

if os.environ.get("OMS_PR"):
  sha = api("/pulls/" + os.environ["OMS_PR"])["head"]["sha"]
  event = "pull_request"
else:
  sha = os.environ["OMS_COMMIT"]
  event = "push"

def finished_run(workflow):
  deadline = time.time() + TIMEOUT
  while True:
    runs = api("/actions/workflows/%s/runs?head_sha=%s&event=%s&per_page=50" % (workflow, sha, event))["workflow_runs"]
    if runs and all(run["status"] == "completed" for run in runs):
      run = max(runs, key=lambda run: run["created_at"])
      print("%s: %s, %s" % (workflow, run["html_url"], run["conclusion"]), flush=True)
      return run
    if time.time() > deadline:
      sys.exit("No finished %s run of %s for %s after %d s" % (event, workflow, sha, TIMEOUT))
    print("Waiting for the %s runs of %s for %s" % (event, workflow, sha), flush=True)
    time.sleep(60)

runs = {}
for name in os.environ["OMS_ARTIFACTS"].split():
  workflow = WORKFLOWS[name]
  if workflow not in runs:
    runs[workflow] = finished_run(workflow)
  run = runs[workflow]
  artifacts = api("/actions/runs/%d/artifacts?name=%s" % (run["id"], name))["artifacts"]
  if not artifacts:
    sys.exit("%s has no artifact %s (%s)" % (run["html_url"], name, run["conclusion"]))
  archive = zipfile.ZipFile(io.BytesIO(download(artifacts[0]["archive_download_url"])))
  archive.extractall(".")
  print("%s: %s" % (name, ", ".join(archive.namelist())), flush=True)
'''
}

def isPR() {
  return env.CHANGE_ID ? true : false
}

def getDeploymentPrefix() {
  if (isPR()) {
    return "experimental/pr-${env.CHANGE_ID}/"
  }
  return "nightly/"
}

// The GitHub workflows run on pushes to these branches and on tags.
def isReleaseBranchOrTag() {
  return env.TAG_NAME || env.BRANCH_NAME == 'master' || env.BRANCH_NAME?.startsWith('maintenance/')
}

def shouldWeUploadDocs() {
  return !isPR() && isReleaseBranchOrTag()
}

def shouldWeUploadArtifacts() {
  if (isPR()) {
    return pullRequest.labels.contains("CI/Upload Artifacts") || params.UPLOAD_BUILD_OPENMODELICA
  }
  return isReleaseBranchOrTag()
}
