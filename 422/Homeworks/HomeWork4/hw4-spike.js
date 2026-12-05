// hw4-spike.js
// (based on 02-recommend.js)
// 
// Spike load on the real action: ask QuickPizza for a vegetarian pizza recommendation.
// Question it answers: how does the main feature behave when a sudden rush hits?
//
// Run:  k6 run --summary-mode=full hw4-spike.js

import http from 'k6/http';
import { check, sleep } from 'k6';

const BASE_URL = __ENV.BASE_URL || 'https://quickpizza.grafana.com';

// Load profile
export const options = {
  // Profile: how the VU count changes over time
  stages: [
    { duration: '5s',  target: 2 },   // Go from 0 --> 2
    { duration: '30s', target: 2 },   // A quiet shop with 2 VUs for 30 s
    { duration: '10s', target: 20 },  // a rush to 20 VUs within 10 s
    { duration: '30s', target: 20 },  // the rush held for 30 s
    { duration: '10s', target: 2 },   // back down to 2 VUs within 10 s
    { duration: '20s', target: 2 },   // quiet again at 2 VUs for 20 s
    { duration: '5s',  target: 0 },   // ramp down from 2 --> 0
  ],

  // Thresholds. P95 of http_req_duration under 1000 ms, http_req_failed under 1%, and checks over 99%.
  thresholds: {
    http_req_duration: ['p(95)<1000'], // latency in ms
    http_req_failed: ['rate<0.01'],   // error rate
    checks: ['rate>0.99'],            // check pass rate
  },

  // useful for our results text and summary
  summaryTrendStats: ['avg', 'min', 'med', 'max', 'p(90)', 'p(95)', 'p(99)'],
};

// helper function to parse a response body, gives null if it isn't valid JSON
function checkJson(res) {
  try {
    return res.json();
  } catch (e) {
    return null;
  }
}

export default function () {
  // The request body: what the customer will and will not eat.
  const restrictions = {
    maxCaloriesPerSlice: 500,
    mustBeVegetarian: true,
    excludedIngredients: ['pepperoni'],
    excludedTools: ['knife'],
    maxNumberOfToppings: 6,
    minNumberOfToppings: 2,
  };

  // QuickPizza wants an Authorization header on every API call.
  // Any 16 character token works for an anonymous visitor.
  const params = {
    headers: {
      'Content-Type': 'application/json',
      Authorization: 'token abcdef0123456789',
    },
  };

  const res = http.post(`${BASE_URL}/api/pizza`, JSON.stringify(restrictions), params);

  // Check the status AND the body: the pizza has to actually be vegetarian.
  check(res, {
    'status is 200': (r) => r.status === 200,
    'pizza is vegetarian': (r) => checkJson(r)?.vegetarian === true,
  });

  sleep(1);
}
