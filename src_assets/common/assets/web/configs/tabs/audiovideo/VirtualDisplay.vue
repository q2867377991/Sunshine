<script setup>
import { computed, onMounted, onUnmounted, ref } from 'vue'
import Checkbox from '../../../Checkbox.vue'
import PlatformLayout from '../../../PlatformLayout.vue'
import { apiFetch } from '../../../fetch_utils'

const props = defineProps({
  platform: String,
  config: Object,
})

const config = ref(props.config)
const enabled = computed(() => {
  const value = config.value.virtual_display
  return value === true || value === 1 || ['enabled', 'enable', 'true', '1', 'yes', 'on'].includes(String(value).toLowerCase())
})
const status = ref(null)
const busy = ref(false)
const message = ref('')
let pollTimer = null

async function refreshStatus() {
  try {
    const response = await apiFetch('./api/virtual-display/status')
    if (!response.ok) {
      return
    }

    status.value = await response.json()
    if (status.value.install_running) {
      startPolling()
    }
    if (status.value.install_success || status.value.install_failed) {
      busy.value = false
      message.value = status.value.install_message || ''
      stopPolling()
    }
  } catch {
    // Keep the previous status when the API is temporarily unavailable.
  }
}

function startPolling() {
  if (pollTimer) {
    return
  }
  pollTimer = setInterval(refreshStatus, 2000)
}

function stopPolling() {
  if (pollTimer) {
    clearInterval(pollTimer)
    pollTimer = null
  }
}

async function installDriver() {
  busy.value = true
  message.value = ''

  try {
    const response = await apiFetch('./api/virtual-display/install', { method: 'POST' })
    const body = await response.json().catch(() => ({}))
    if (!response.ok) {
      message.value = body.error || ''
      busy.value = false
      return
    }

    message.value = body.message || ''
    startPolling()
  } catch {
    busy.value = false
  }
}

onMounted(refreshStatus)
onUnmounted(stopPolling)
</script>

<template>
  <PlatformLayout :platform="platform">
    <template #windows>
      <div class="mb-3">
        <Checkbox
          id="virtual_display"
          locale-prefix="config"
          v-model="config.virtual_display"
          default="false"
        />

        <div v-if="enabled" class="mt-2 ps-4">
          <label for="virtual_display_target" class="form-label">
            {{ $t('config.virtual_display_target') }}
          </label>
          <select class="form-select" id="virtual_display_target" v-model="config.virtual_display_target">
            <option value="virtual">{{ $t('config.virtual_display_target_virtual') }}</option>
            <option value="physical">{{ $t('config.virtual_display_target_physical') }}</option>
          </select>
          <div class="form-text">{{ $t('config.virtual_display_target_desc') }}</div>
        </div>

        <div v-if="enabled" class="mt-2 ps-4">
          <label for="virtual_display_device" class="form-label">
            {{ $t('config.virtual_display_device') }}
          </label>
          <input
            type="text"
            class="form-control"
            id="virtual_display_device"
            placeholder="{de9bb7e2-186e-505b-9e93-f48793333810}"
            v-model="config.virtual_display_device"
          />
          <div class="form-text">{{ $t('config.virtual_display_device_desc') }}</div>
        </div>
      </div>

      <div v-if="enabled">
        <div v-if="status === null" class="form-text">{{ $t('config.virtual_display_checking') }}</div>

        <div v-else-if="status.install_running" class="alert alert-info">
          {{ $t('config.virtual_display_install_running') }}
          <div class="form-text">{{ $t('config.virtual_display_uac_hint') }}</div>
        </div>

        <div v-else-if="status.install_failed" class="alert alert-danger">
          {{ $t('config.virtual_display_install_failed') }}
          <div class="form-text">{{ status.install_message }}</div>
        </div>

        <div v-else-if="status.install_success" class="alert alert-success">
          {{ $t('config.virtual_display_install_succeeded') }}
          <div class="form-text">{{ status.install_message }}</div>
        </div>

        <div v-else-if="status.driver_installed" class="alert alert-success">
          <div>{{ $t('config.virtual_display_installed') }}</div>
          <div v-if="!status.available" class="form-text">
            {{ status.elevated ? $t('config.virtual_display_idle_disabled') : $t('config.virtual_display_installed_no_display') }}
          </div>
          <div v-if="status.resolutions && status.resolutions.length" class="form-text">
            {{ $t('config.virtual_display_configured_resolutions') }}: {{ status.resolutions.join(', ') }}
          </div>
          <div v-if="status.refresh_rates && status.refresh_rates.length" class="form-text">
            {{ $t('config.virtual_display_configured_rates') }}: {{ status.refresh_rates.join(', ') }}
          </div>
          <button
            v-if="status.bundled"
            type="button"
            class="btn btn-secondary btn-sm mt-2"
            :disabled="busy"
            @click="installDriver"
          >
            {{ busy ? $t('config.virtual_display_installing') : $t('config.virtual_display_apply_modes') }}
          </button>
          <div class="form-text">{{ $t('config.virtual_display_apply_modes_desc') }}</div>
        </div>

        <div v-else class="alert alert-secondary">
          <div>{{ $t('config.virtual_display_not_installed') }}</div>
          <button
            v-if="status.bundled"
            type="button"
            class="btn btn-primary btn-sm mt-2"
            :disabled="busy"
            @click="installDriver"
          >
            {{ busy ? $t('config.virtual_display_installing') : $t('config.virtual_display_install') }}
          </button>
          <div v-else class="form-text">
            {{ $t('config.virtual_display_bundle_missing') }}
            <a href="https://github.com/VirtualDrivers/Virtual-Display-Driver" target="_blank" rel="noopener">
              Virtual Display Driver
            </a>
          </div>
        </div>

        <div v-if="message" class="form-text">{{ message }}</div>
      </div>
    </template>
  </PlatformLayout>
</template>
