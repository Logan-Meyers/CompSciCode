// hw4-customer.js
// (based on: 04-lifecycle.js)
// A logged-in customer: register and log in once per VU, then recommend and rate pizzas, then clean up.
// Shows the three lifecycle stages (setup, default, teardown) and groups.
// (Though setup and teardown no longer do anything, not needed)
//
// Run:  k6 run --summary-mode=full hw4-customer.js
// (full mode adds one block per group to the summary; the default summary shows totals only)

import http from 'k6/http';
import { check, group, sleep } from 'k6';

const BASE_URL = __ENV.BASE_URL || 'https://quickpizza.grafana.com';
const JSON_HEADERS = { 'Content-Type': 'application/json' };

// copied example from Claude, changed numbers to instruction nums
// Ramp up to 5 VUs over 20 s, hold 5 VUs for 1 min, ramp down to 0 over 20 s.
export const options = {
  // Profile: how the VU count changes over time
  stages: [
    { duration: '20s', target: 5 }, // ramp up
    { duration: '1m', target: 5 },  // hold (steady load)
    { duration: '20s', target: 0 }, // ramp down
  ],

  // Thresholds: pass/fail rules for the whole run
  thresholds: {
    http_req_duration: ['p(95)<500'], // latency in ms
    http_req_failed: ['rate<0.01'],   // error rate
    checks: ['rate>0.99'],            // check pass rate
  },

  // useful for our results text and summary
  summaryTrendStats: ['avg', 'min', 'med', 'max', 'p(90)', 'p(95)', 'p(99)'],
};

// init code runs once per VU, so each VU gets its own copy of these
let loggedIn = false;
let vu_token;

// quick function to combine the json headers and the token into one item
function authHeaders() {
  return { ...JSON_HEADERS, Authorization: `token ${vu_token}` };
}

// helper function to parse a response body, gives null if it isn't valid JSON
function checkJson(res) {
  try {
    return res.json();
  } catch (e) {
    return null;
  }
}

// register a fresh user and log in
function login() {
  // VU number + time keeps it unique across VUs and runs (well under 32 chars)
  // Date.now() returns a 13-digit number of ms until the like 2200's
  const credentials = JSON.stringify({ username: `vu${__VU}-${Date.now()}`, password: 'pizza-demo-pass' });

  // send a post request to try to register this VU's username and password
  let res = http.post(`${BASE_URL}/api/users`, credentials, { headers: JSON_HEADERS });
  check(res, { 'register status is 201': (r) => r.status === 201 });

  // send a post request to try to login with this VU's username and password
  res = http.post(`${BASE_URL}/api/users/token/login`, credentials, { headers: JSON_HEADERS });
  const ok = check(res, { 'login status is 200': (r) => r.status === 200 });

  // if we successfully logged in, set the token for this VU
  if (ok) {
    vu_token = checkJson(res)?.token;
    loggedIn = Boolean(vu_token);
  }
}

// SETUP: runs ONCE, before any VU starts.
// Whatever it returns is handed to every VU (default function) and to teardown.
export function setup() {
  // do nothing.... nothing needed for this one
}

// DEFAULT FUNCTION: one iteration, run over and over by every VU.
export default function () {
  // check if not logged in already for this VU
  if (!loggedIn) {
    login();
  }

  // fix a failed login by sleeping and retrying on the next iteration
  if (!loggedIn) {
    sleep(1);
    return;
  }

  // temp variables to be used during this little 'session'
  let tool;
  let pizza;
  let ratingId;

  // ----- Group 1 -----
  group('browse menu', () => {
    const toppings = http.get(`${BASE_URL}/api/ingredients/topping`, { headers: authHeaders() });
    check(toppings, {
      'toppings status is 200': (r) => r.status === 200,
      'toppings not empty': (r) => checkJson(r)?.ingredients?.length > 0,
    });

    const tools = http.get(`${BASE_URL}/api/tools`, { headers: authHeaders() });
    check(tools, {
      'tools status is 200': (r) => r.status === 200,
      'tools not empty': (r) => checkJson(r)?.tools?.length > 0,
    });

    tool = checkJson(tools)?.tools?.[0];
  });
  sleep(1);

  // ----- Group 2 -----
  group('recommend', () => {
    const body = JSON.stringify({ mustBeVegetarian: true, excludedTools: [tool] });
    const res = http.post(`${BASE_URL}/api/pizza`, body, { headers: authHeaders() });
    check(res, {
      'recommend status is 200': (r) => r.status === 200,
      'pizza is vegetarian': (r) => checkJson(r)?.vegetarian === true,
      'excluded tool not used': (r) => {
        const usedTool = checkJson(r)?.pizza?.tool;
        return usedTool !== undefined && usedTool !== tool;
      },
    });

    pizza = checkJson(res)?.pizza;
  });
  sleep(1);

  // ----- Group 3 -----
  group('rate', () => {
    const body = JSON.stringify({ pizza_id: pizza?.id, stars: 5 });
    const res = http.post(`${BASE_URL}/api/ratings`, body, { headers: authHeaders() });
    check(res, {
      'rate status is 201': (r) => r.status === 201,
      'rating has 5 stars': (r) => checkJson(r)?.stars === 5,
    });

    ratingId = checkJson(res)?.id;
  });
  sleep(1);

  // ----- Group 4 -----
  group('review my ratings', () => {
    const res = http.get(`${BASE_URL}/api/ratings`, { headers: authHeaders() });
    check(res, {
      'ratings status is 200': (r) => r.status === 200,
      'new rating is listed': (r) => checkJson(r)?.ratings?.some((rating) => rating.id === ratingId) === true,
    });
  });
  sleep(1);

  // ----- Group 5 -----
  group('change my mind', () => {
    const body = JSON.stringify({ stars: 2 });
    // name tag so every rating id doesn't become its own URL in the metrics
    const res = http.put(`${BASE_URL}/api/ratings/${ratingId}`, body, {
      headers: authHeaders(),
      tags: { name: `${BASE_URL}/api/ratings/{id}` },
    });
    check(res, {
      'update status is 200': (r) => r.status === 200,
      'rating has 2 stars': (r) => checkJson(r)?.stars === 2,
    });
  });
  sleep(1);

  // ----- Group 6 -----
  group('remove rating', () => {
    const deleted = http.del(`${BASE_URL}/api/ratings/${ratingId}`, null, {
      headers: authHeaders(),
      tags: { name: `${BASE_URL}/api/ratings/{id}` },
    });
    check(deleted, { 'delete status is 204': (r) => r.status === 204 });

    const res = http.get(`${BASE_URL}/api/ratings`, { headers: authHeaders() });
    check(res, {
      'ratings after delete status is 200': (r) => r.status === 200,
      'deleted rating is gone': (r) => checkJson(r)?.ratings?.some((rating) => rating.id === ratingId) === false,
    });
  });
}

// TEARDOWN: runs ONCE, after all VUs are done.
export function teardown(data) {
  // nothing.... to do, cleanup was done in the default function at the end
}
